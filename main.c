/* USER CODE BEGIN Header /
/*

@file : main.c
@brief : Akıllı Kasa - Kalıcı Şifreli Sürüm
/
/ USER CODE END Header */

#include "main.h"
#include "ssd1306.h"
#include "ssd1306_fonts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;
TIM_HandleTypeDef htim2; // Encoder
TIM_HandleTypeDef htim3; // Servo PWM
TIM_HandleTypeDef htim6; // Sistem Kesmesi

/* USER CODE BEGIN PV */
typedef enum {
MENU_ANA,
SIFRE_GIRIS_EKRANI,
SIFRE_DEGISTIR_MEVCUT,
SIFRE_DEGISTIR_YENI,
SIFRE_DEGISTIR_TEKRAR,
SIFRE_DOGRU_EKRANI,
KASA_KAPANDI_EKRANI,
KILITLI,
MESAJ_GOSTER,
SIFRE_DEGISTIR_BILGI
} SistemDurumu;

SistemDurumu durum = MENU_ANA;

// ========== FLASH BELLEK ADRESLERİ ==========
#define FLASH_DATA_ADDR 0x0801FC00

uint16_t dogru_sifre = 1234; //bit haneye göre ayarlanır
uint8_t girilen_sifre_dizi[4] = {0, 0, 0, 0}; // 4 ü ve sıfırları değiştirebilirsin
uint16_t yeni_sifre = 0;
uint8_t sifre_index = 0;
uint8_t deneme_hakki = 2;
uint32_t kilitli_baslangic = 0;
uint32_t kilitli_sure = 10;

uint8_t menu_secimi = 1;
int16_t encoder_prev_value = 32768;
int16_t encoder_birikim = 0;
const int16_t ENCODER_ESIK = 3; //encoder hassasiyet ayarı
uint8_t secili_rakam = 0;

uint8_t last_sw_state = 1;
uint8_t sw_debounce_counter = 0;
uint8_t sw_triggered = 0;

uint8_t ekran_guncelle = 1;
uint8_t mesaj_sure = 0;
SistemDurumu mesaj_sonrasi_durum;

uint8_t alarm_sayac = 0;
volatile uint8_t servo_kapat_flag = 0;
volatile uint32_t kilitli_sayaç = 0;

// Buzzer bip için değişkenler
volatile uint8_t buzzer_bip_flag = 0;
volatile uint32_t buzzer_bip_sure = 0;
/* USER CODE END PV */

/* Prototypes */
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM2_Init(void);
static void MX_TIM3_Init(void);
static void MX_TIM6_Init(void);
void Error_Handler(void);

void Servo_Yaz(uint8_t aci);
void OLED_AnaMenu_Ciz(void);
void OLED_Sifre_Ekran_Ciz(char* baslik);
void OLED_SifreDogru_Ciz(void);
void OLED_KasaKapandi_Ciz(void);
void OLED_SifreDegistirBilgi_Ciz(uint16_t yeni_sifre);
void OLED_MesajGoster(char* mesaj, uint8_t sure_saniye, SistemDurumu sonraki_durum);
void SifreEkleDigit(uint8_t rakam);
void SifreTemizle(void);
void SifreKontrolEt(void);
void SifreDegistirKontrol(void);
void Buzzer_Bip(uint16_t sure_ms);
void KasayiKapat(void);

// FLASH Fonksiyonları
void FLASH_SifreKaydet(uint16_t sifre);
uint16_t FLASH_SifreOku(void);
void FLASH_SayfaSil(void);
uint8_t FLASH_VeriVarMi(void);

int main(void)
{
HAL_Init();
SystemClock_Config();
MX_GPIO_Init();
MX_I2C1_Init();
MX_TIM2_Init();
MX_TIM3_Init();
MX_TIM6_Init();

ssd1306_Init();

// ========== KALICI ŞİFREYİ OKU ==========
if (FLASH_VeriVarMi()) {
dogru_sifre = FLASH_SifreOku();
} else {
dogru_sifre = 1234;
FLASH_SifreKaydet(dogru_sifre);
}

// ENCODER BAŞLATMA
HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
__HAL_TIM_SET_COUNTER(&htim2, 32768);

// SERVO & TIMER BAŞLATMA
HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1);
HAL_TIM_Base_Start_IT(&htim6);

Servo_Yaz(180); // Başlangıçta kasa kapalı

while (1)
{
// Buzzer bip kontrolü
if (buzzer_bip_flag == 1) {
buzzer_bip_flag = 2;
HAL_GPIO_WritePin(GPIOA, GPIO_PIN_9, GPIO_PIN_SET);
}
if (buzzer_bip_flag == 2 && (HAL_GetTick() >= buzzer_bip_sure)) {
buzzer_bip_flag = 0;
HAL_GPIO_WritePin(GPIOA, GPIO_PIN_9, GPIO_PIN_RESET);
}

if (servo_kapat_flag) {
    KasayiKapat();
}

if (durum == KILITLI) {
    uint32_t gecen_sure = (HAL_GetTick() - kilitli_baslangic) / 1000;
    int32_t kalan_sn = kilitli_sure - gecen_sure;

    if (kalan_sn <= 0) {
        durum = MENU_ANA;
        deneme_hakki = 2;
        SifreTemizle();
        ekran_guncelle = 1;

        // LED ve Buzzer'ı kesinlikle söndür (alarm durdu)
        HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_RESET);
        alarm_sayac = 0;
    } else {
        if (kalan_sn != kilitli_sayaç) {
            kilitli_sayaç = kalan_sn;
            ekran_guncelle = 1;
        }
    }
}

if (ekran_guncelle == 1) {
  switch(durum) {
    case MENU_ANA: OLED_AnaMenu_Ciz(); break;
    case SIFRE_GIRIS_EKRANI: OLED_Sifre_Ekran_Ciz("SIFRE GIR"); break;
    case SIFRE_DEGISTIR_MEVCUT: OLED_Sifre_Ekran_Ciz("MEVCUT SIFRE"); break;
    case SIFRE_DEGISTIR_YENI: OLED_Sifre_Ekran_Ciz("YENI SIFRE"); break;
    case SIFRE_DEGISTIR_TEKRAR: OLED_Sifre_Ekran_Ciz("TEKRAR GIR"); break;
    case SIFRE_DOGRU_EKRANI: OLED_SifreDogru_Ciz(); break;
    case KASA_KAPANDI_EKRANI: OLED_KasaKapandi_Ciz(); break;
    case SIFRE_DEGISTIR_BILGI: OLED_SifreDegistirBilgi_Ciz(yeni_sifre); break;
    case KILITLI:
      {
        char str[20];
        uint32_t gecen_sure = (HAL_GetTick() - kilitli_baslangic) / 1000;
        int32_t kalan_sn = kilitli_sure - gecen_sure;
        ssd1306_Fill(Black);
        ssd1306_SetCursor(20, 15);
        ssd1306_WriteString("KASA KILITLI!", Font_7x10, White);
        sprintf(str, "SURE: %ld SN", kalan_sn);
        ssd1306_SetCursor(30, 40);
        ssd1306_WriteString(str, Font_7x10, White);
        ssd1306_UpdateScreen();
      }
      break;
    default: break;
  }
  ekran_guncelle = 0;
}

if (durum == MESAJ_GOSTER && mesaj_sure > 0) {
  HAL_Delay(10);
  if (--mesaj_sure == 0) {
      durum = mesaj_sonrasi_durum;
      SifreTemizle();
      ekran_guncelle = 1;
  }
}

HAL_Delay(1);
}
}

// ========== KASA KAPATMA FONKSİYONU ==========
void KasayiKapat(void) {
Servo_Yaz(180);
servo_kapat_flag = 0;
durum = KASA_KAPANDI_EKRANI;
SifreTemizle();
ekran_guncelle = 1;
Buzzer_Bip(100);
}

// ========== BUZZER BİP FONKSİYONU ==========
void Buzzer_Bip(uint16_t sure_ms) {
buzzer_bip_flag = 1;
buzzer_bip_sure = HAL_GetTick() + sure_ms;
}

// ========== FLASH FONKSİYONLARI ==========
uint8_t FLASH_VeriVarMi(void) {
uint16_t okunan = (__IO uint16_t)FLASH_DATA_ADDR;
return (okunan != 0xFFFF);
}

void FLASH_SayfaSil(void) {
HAL_FLASH_Unlock();
FLASH_EraseInitTypeDef eraseInit;
eraseInit.TypeErase = FLASH_TYPEERASE_PAGES;
eraseInit.Banks = FLASH_BANK_1;
eraseInit.Page = 127;
eraseInit.NbPages = 1;
uint32_t pageError = 0;
HAL_FLASHEx_Erase(&eraseInit, &pageError);
HAL_FLASH_Lock();
}

void FLASH_SifreKaydet(uint16_t sifre) {
__disable_irq();
FLASH_SayfaSil();
HAL_FLASH_Unlock();
uint64_t veri64 = (uint64_t)sifre;
HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, FLASH_DATA_ADDR, veri64);
HAL_FLASH_Lock();
__enable_irq();
}

uint16_t FLASH_SifreOku(void) {
return (__IO uint16_t)FLASH_DATA_ADDR;
}

void Servo_Yaz(uint8_t aci) {
uint16_t pulse;
if(aci == 0) pulse = 50;
else if(aci == 90) pulse = 100;
else if(aci == 180) pulse = 150;
else pulse = 50 + ((aci * 100) / 180);
if(pulse < 50) pulse = 50;
if(pulse > 150) pulse = 150;
__HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, pulse);
HAL_Delay(15);
}

/* --- KESME DÖNGÜSÜ (TIM6) --- */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef htim) {
if (htim->Instance == TIM6) {
// SADECE KILITLI durumunda LED ve Buzzer çalışsın (bip sesi ile karışmasın)
if (durum == KILITLI && buzzer_bip_flag == 0) {
if (++alarm_sayac >= 25) { //2520ms tım6 var 25 değeri değiştirilerek buzzer ve led yanma süresi ayarlanabilir
HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_8);
HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_9);
alarm_sayac = 0;
}
} else {
// Kilitli değilse LED ve Buzzer sönük olsun (her ihtimale karşı)
HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_RESET);
alarm_sayac = 0;
}

// Encoder Okuma
int16_t enc = (int16_t)__HAL_TIM_GET_COUNTER(&htim2);
int16_t diff = enc - encoder_prev_value;
encoder_birikim += diff;
if (abs(encoder_birikim) >= ENCODER_ESIK) {
  int8_t yon = (encoder_birikim > 0) ? 1 : -1;
  if (durum == MENU_ANA) {
      // 3 seçenekli menü: 1,2,3 arasında dolaş
      menu_secimi = (yon > 0) ? (menu_secimi % 3) + 1 : (menu_secimi == 1 ? 3 : menu_secimi - 1); //3 ü değiştir
      ekran_guncelle = 1;
  }
  else if (durum >= SIFRE_GIRIS_EKRANI && durum <= SIFRE_DEGISTIR_TEKRAR) {
    secili_rakam = (yon > 0) ? (secili_rakam + 1) % 10 : (secili_rakam == 0 ? 9 : secili_rakam - 1);
    ekran_guncelle = 1;
  }
  encoder_birikim = 0;
}
encoder_prev_value = enc;

// Buton okuma ve debounce
uint8_t current_sw = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_4);

if (last_sw_state == 1 && current_sw == 0) {
    sw_debounce_counter = 5;
    sw_triggered = 1;
}

if (sw_debounce_counter > 0) {
  sw_debounce_counter--;
  if (sw_debounce_counter == 0 && sw_triggered) {
    // Her buton basışında kısa bip sesi
    Buzzer_Bip(50);

    if (durum == MENU_ANA) {
      if (menu_secimi == 1) {
          durum = SIFRE_GIRIS_EKRANI;
          SifreTemizle();
          ekran_guncelle = 1;
      } else if (menu_secimi == 2) {
          durum = SIFRE_DEGISTIR_MEVCUT;
          deneme_hakki = 2;
          SifreTemizle();
          ekran_guncelle = 1;
      } else if (menu_secimi == 3) {
          if (servo_kapat_flag == 0) servo_kapat_flag = 1;
      }

    }
    else if (durum == SIFRE_DOGRU_EKRANI) {
      durum = MENU_ANA;
      ekran_guncelle = 1;
    }
    else if (durum == KASA_KAPANDI_EKRANI) {
      durum = MENU_ANA;
      ekran_guncelle = 1;
    }
    else if (durum == SIFRE_DEGISTIR_BILGI) {
      durum = MENU_ANA;
      ekran_guncelle = 1;
    }
    else if (durum >= SIFRE_GIRIS_EKRANI && durum <= SIFRE_DEGISTIR_TEKRAR) {
      SifreEkleDigit(secili_rakam);
      secili_rakam = 0;
    }

    sw_triggered = 0;
  }
}
last_sw_state = current_sw;
}
}

/* --- OLED Çizimleri --- /
void OLED_Sifre_Ekran_Ciz(char baslik) {
char sifre_str[20]; char bilgi_str[15]; char haneler[4] = {'-', '-', '-', '-'}; //hane sayısı
ssd1306_Fill(Black);
ssd1306_SetCursor(25, 0); ssd1306_WriteString(baslik, Font_7x10, White);
ssd1306_Line(0, 12, 128, 12, White);
for(int i = 0; i < 4; i++) { //hane sayısı 4tür
if (i < sifre_index) haneler[i] = '*';
else if (i == sifre_index) haneler[i] = secili_rakam + '0';
}
sprintf(sifre_str, "%c %c %c %c", haneler[0], haneler[1], haneler[2], haneler[3]); //hane sayısını hallet
ssd1306_SetCursor(35, 28); ssd1306_WriteString(sifre_str, Font_7x10, White);
sprintf(bilgi_str, "SEC: %d", secili_rakam);
ssd1306_SetCursor(5, 52); ssd1306_WriteString(bilgi_str, Font_7x10, White);
if (durum == SIFRE_GIRIS_EKRANI || durum == SIFRE_DEGISTIR_MEVCUT) {
sprintf(bilgi_str, "HAK: %d", deneme_hakki);
ssd1306_SetCursor(80, 52); ssd1306_WriteString(bilgi_str, Font_7x10, White);
}
ssd1306_UpdateScreen();
}

void OLED_AnaMenu_Ciz(void) {
ssd1306_Fill(Black);
ssd1306_SetCursor(25, 0);
ssd1306_WriteString("AKILLI KASA", Font_7x10, White);
ssd1306_Line(0, 12, 128, 12, White);
ssd1306_SetCursor(0, 22);
ssd1306_WriteString(menu_secimi == 1 ? "> 1.SIFRE GIR" : " 1.SIFRE GIR", Font_7x10, White);
ssd1306_SetCursor(0, 38);
ssd1306_WriteString(menu_secimi == 2 ? "> 2.SIFRE DEGISTIR" : " 2.SIFRE DEGISTIR", Font_7x10, White);
ssd1306_SetCursor(0, 54);
ssd1306_WriteString(menu_secimi == 3 ? "> 3.KASAYI KAPAT" : " 3.KASAYI KAPAT", Font_7x10, White);
//yeni menü eklenecekse buraya
ssd1306_UpdateScreen();
}

void OLED_SifreDogru_Ciz(void) {
ssd1306_Fill(Black);
ssd1306_SetCursor(30, 20);
ssd1306_WriteString("SIFRE DOGRU!", Font_7x10, White);
ssd1306_SetCursor(25, 40);
ssd1306_WriteString("KASA ACIK", Font_7x10, White);
ssd1306_SetCursor(15, 55);
ssd1306_WriteString("TUSLA KAPAT", Font_7x10, White);
ssd1306_UpdateScreen();
Servo_Yaz(0);
}

void OLED_KasaKapandi_Ciz(void) {
ssd1306_Fill(Black);
ssd1306_SetCursor(20, 25);
ssd1306_WriteString("KASA KAPANDI!", Font_7x10, White);
ssd1306_SetCursor(15, 45);
ssd1306_WriteString("MENU ICIN TUSLA", Font_7x10, White);
ssd1306_UpdateScreen();
}

void OLED_SifreDegistirBilgi_Ciz(uint16_t yeni_sifre) {
char msg[25];
ssd1306_Fill(Black);
ssd1306_SetCursor(10, 15);
ssd1306_WriteString("SIFRE DEGISTI!", Font_7x10, White);
sprintf(msg, "YENI SIFRE: %04d", yeni_sifre);
ssd1306_SetCursor(15, 35);
ssd1306_WriteString(msg, Font_7x10, White);
ssd1306_SetCursor(20, 55);
ssd1306_WriteString("MENU ICIN TUSLA", Font_7x10, White);
ssd1306_UpdateScreen();
Buzzer_Bip(500);
}

void OLED_MesajGoster(char* mesaj, uint8_t sure_saniye, SistemDurumu sonraki_durum) {
ssd1306_Fill(Black);
ssd1306_SetCursor(10, 30); ssd1306_WriteString(mesaj, Font_7x10, White);
ssd1306_UpdateScreen();
mesaj_sure = sure_saniye * 50;
mesaj_sonrasi_durum = sonraki_durum;
durum = MESAJ_GOSTER;
}

/* --- Mantık Fonksiyonları (Şifre, Şifre Değiştirme) --- */
void SifreEkleDigit(uint8_t rakam) {
if (sifre_index < 4) { //değiştirmek istersen hane sayısını 4 leri değiştir.
girilen_sifre_dizi[sifre_index++] = rakam;
ekran_guncelle = 1;
if (sifre_index == 4) {
if (durum == SIFRE_GIRIS_EKRANI) SifreKontrolEt();
else SifreDegistirKontrol();
}
}
}

void SifreTemizle(void) {
sifre_index = 0; secili_rakam = 0;
memset(girilen_sifre_dizi, 0, 4);
}

void SifreKontrolEt(void) {
uint16_t toplam = girilen_sifre_dizi[0]*1000 + girilen_sifre_dizi[1]*100 + girilen_sifre_dizi[2]*10 + girilen_sifre_dizi[3]; //hane ayarla
if (toplam == dogru_sifre) {
durum = SIFRE_DOGRU_EKRANI;
deneme_hakki = 2;
ekran_guncelle = 1;
}
else {
if (--deneme_hakki == 0) {
kilitli_baslangic = HAL_GetTick();
kilitli_sayaç = kilitli_sure;
durum = KILITLI;
ekran_guncelle = 1;
} else {
OLED_MesajGoster("HATALI SIFRE!", 1, SIFRE_GIRIS_EKRANI);
}
}
}

void SifreDegistirKontrol(void) {
uint16_t toplam = girilen_sifre_dizi[0]*1000 + girilen_sifre_dizi[1]*100 + girilen_sifre_dizi[2]*10 + girilen_sifre_dizi[3]; //hane ayarı

if (durum == SIFRE_DEGISTIR_MEVCUT) {
if (toplam == dogru_sifre) {
durum = SIFRE_DEGISTIR_YENI;
SifreTemizle();
ekran_guncelle = 1;
} else {
if (--deneme_hakki == 0) {
kilitli_baslangic = HAL_GetTick();
kilitli_sayaç = kilitli_sure;
durum = KILITLI;
ekran_guncelle = 1;
} else {
OLED_MesajGoster("YANLIS SIFRE!", 1, SIFRE_DEGISTIR_MEVCUT);
}
}
}
else if (durum == SIFRE_DEGISTIR_YENI) {
yeni_sifre = toplam;
durum = SIFRE_DEGISTIR_TEKRAR;
SifreTemizle();
ekran_guncelle = 1;
}
else if (durum == SIFRE_DEGISTIR_TEKRAR) {
if (toplam == yeni_sifre) {
dogru_sifre = yeni_sifre;
FLASH_SifreKaydet(dogru_sifre);
durum = SIFRE_DEGISTIR_BILGI;
ekran_guncelle = 1;
} else {
OLED_MesajGoster("SIFRE UYUSMADI!", 1, SIFRE_DEGISTIR_MEVCUT);
}
}
}

/* --- CubeMX Donanım Ayarları --- */
void SystemClock_Config(void) {
RCC_OscInitTypeDef RCC_OscInitStruct = {0};
RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);
RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
RCC_OscInitStruct.HSIState = RCC_HSI_ON;
RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
RCC_OscInitStruct.PLL.PLLM = RCC_PLLM_DIV4;
RCC_OscInitStruct.PLL.PLLN = 85;
RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
HAL_RCC_OscConfig(&RCC_OscInitStruct);
RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4);
}

static void MX_TIM3_Init(void) {
TIM_OC_InitTypeDef sConfigOC = {0};
htim3.Instance = TIM3;
htim3.Init.Prescaler = 1700 - 1;
htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
htim3.Init.Period = 1000 - 1;
htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
if (HAL_TIM_PWM_Init(&htim3) != HAL_OK) Error_Handler();
sConfigOC.OCMode = TIM_OCMODE_PWM1;
sConfigOC.Pulse = 50;
sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_1) != HAL_OK) Error_Handler();
}

static void MX_GPIO_Init(void) {
GPIO_InitTypeDef GPIO_InitStruct = {0};
__HAL_RCC_GPIOA_CLK_ENABLE();
__HAL_RCC_GPIOB_CLK_ENABLE();

// PA6 - Servo PWM
GPIO_InitStruct.Pin = GPIO_PIN_6;
GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
GPIO_InitStruct.Pull = GPIO_NOPULL;
GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
GPIO_InitStruct.Alternate = GPIO_AF2_TIM3;
HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

// PA8 - LED, PA9 - Buzzer
GPIO_InitStruct.Pin = GPIO_PIN_8 | GPIO_PIN_9;
GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
GPIO_InitStruct.Pull = GPIO_NOPULL;
GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

// PA4 - Buton
GPIO_InitStruct.Pin = GPIO_PIN_4;
GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
GPIO_InitStruct.Pull = GPIO_PULLUP;
HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
}

static void MX_I2C1_Init(void) {
hi2c1.Instance = I2C1;
hi2c1.Init.Timing = 0x40621236;
hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
hi2c1.Init.OwnAddress2 = 0;
hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
if (HAL_I2C_Init(&hi2c1) != HAL_OK) Error_Handler();
}

static void MX_TIM2_Init(void) {
TIM_Encoder_InitTypeDef sEncoderConfig = {0};
TIM_MasterConfigTypeDef sMasterConfig = {0};
htim2.Instance = TIM2;
htim2.Init.Prescaler = 0;
htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
htim2.Init.Period = 65535;
htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
sEncoderConfig.EncoderMode = TIM_ENCODERMODE_TI12;
sEncoderConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
sEncoderConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
sEncoderConfig.IC1Prescaler = TIM_ICPSC_DIV1;
sEncoderConfig.IC1Filter = 6;
sEncoderConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
sEncoderConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
sEncoderConfig.IC2Prescaler = TIM_ICPSC_DIV1;
sEncoderConfig.IC2Filter = 6;
if (HAL_TIM_Encoder_Init(&htim2, &sEncoderConfig) != HAL_OK) Error_Handler();
sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK) Error_Handler();
}

static void MX_TIM6_Init(void) {
htim6.Instance = TIM6;
htim6.Init.Prescaler = 1700 - 1;
htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
htim6.Init.Period = 1000 - 1;
htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
if (HAL_TIM_Base_Init(&htim6) != HAL_OK) Error_Handler();

HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 0, 0);
HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
}

void Error_Handler(void) {
__disable_irq();
while (1) {}
}
