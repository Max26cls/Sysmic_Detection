/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2026 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"
#include "lwip.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include <math.h>      /* sqrtf */
#include <stdio.h>
#include <string.h>
#include "broadcast.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct
{
	char source[16];
	char texte[80];;
} DebugMsg_t;

typedef struct
{
	uint16_t x;
	uint16_t y;
	uint16_t z;
}Mesure_t;

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define MOY_GLISSANTE_N   10U       /* moyenne glissante sur 10 mesures      */
#define FENETRE_RMS       100U      /* 100 mesures = 1 s à 100 Hz            */
#define ADC_VERS_MV       (3300.0f / 4095.0f)   /* 12 bits, Vref = 3,3 V     */
#define MV_PAR_G          330.0f    /* ADXL335 alimenté en 3,3 V : ~330 mV par g */
#define SEUIL_ALERTE_MG   100U      /* norme > 100 mg (0,1 g) = secousse          */
#define HISTO_RMS_S       60U       /* max sur les 60 dernières secondes     */

#define ADC_NB_VOIES       3U    /* X, Y, Z                                */
#define DEBUG_QUEUE_LEN    16U   /* 16 messages max en attente pour l'UART */
#define CLIENT_PERIODE_MS  60000U   /* synchronisation toutes les 60 s */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;

I2C_HandleTypeDef hi2c1;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart3;

PCD_HandleTypeDef hpcd_USB_OTG_FS;

osThreadId defaultTaskHandle;
osThreadId masterTaskHandle;
osThreadId acquisitionTaskHandle;
osThreadId heartbeatTaskHandle;
osThreadId broadcastTaskHandle;
osThreadId debugTaskHandle;
osThreadId listenTaskHandle;
osThreadId traitementTaskHandle;
osThreadId serveurTaskHandle;
osThreadId clientTaskHandle;
osThreadId rtcTaskHandle;
osMessageQId debugQueueHandle;
uint8_t debugQueueBuffer[ 16 * sizeof( DebugMsg_t ) ];
osStaticMessageQDef_t debugQueueControlBlock;
osMessageQId mesureQueueHandle;
uint8_t mesureQueueBuffer[ 32 * sizeof( Mesure_t ) ];
osStaticMessageQDef_t mesureQueueControlBlock;
osSemaphoreId semBoutonHandle;
osStaticSemaphoreDef_t semBoutonControlBlock;
/* USER CODE BEGIN PV */

static volatile uint8_t systemeEnMarche = 0U;   /* écrit par masterTask  */
static volatile uint8_t reseauPret      = 0U;   /* écrit par defaultTask */

static uint16_t          adcBuffer[ADC_NB_VOIES];
static volatile uint8_t  dmaConvComplete = 0U;
static volatile uint32_t nbConvDma       = 0U;
static volatile uint32_t rmsMax60        = 0U;   /* écrit par traitementTask, lu par serveurTask */
static volatile uint8_t  alerteLocale    = 0U;   /* 1 = secousse dans les 60 dernières s         */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MPU_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_ADC1_Init(void);
static void MX_USART3_UART_Init(void);
static void MX_USB_OTG_FS_PCD_Init(void);
static void MX_TIM2_Init(void);
static void MX_I2C1_Init(void);
void StartDefaultTask(void const * argument);
void StartMasterTask(void const * argument);
void StartAquisitionTask(void const * argument);
void StartHeartbeatTask(void const * argument);
void StartBroadcastTask(void const * argument);
void StartDebugTask(void const * argument);
void StartListenTask(void const * argument);
void StartTraitementTask(void const * argument);
void StartServeurTask(void const * argument);
void StartClientTask(void const * argument);
void StartRTCTask(void const * argument);

/* USER CODE BEGIN PFP */
static void Debug_EnvoyerMessage(const char *source, const char *texte);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* Dépose un message dans la queue de debug.
   Timeout 0 : si la queue est pleine, le message est perdu,
   mais la tâche qui appelle n'attend jamais. */

static void Debug_EnvoyerMessage(const char *source, const char *texte)
{
	DebugMsg_t msg;

	snprintf(msg.source, sizeof(msg.source), "%s", source);
	snprintf(msg.texte,  sizeof(msg.texte),  "%s", texte);
	xQueueSend(debugQueueHandle, &msg, 0);
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_USART3_UART_Init();
  MX_USB_OTG_FS_PCD_Init();
  MX_TIM2_Init();
  MX_I2C1_Init();
  /* USER CODE BEGIN 2 */

  /* USER CODE END 2 */

  /* USER CODE BEGIN RTOS_MUTEX */

  /* USER CODE END RTOS_MUTEX */

  /* Create the semaphores(s) */
  /* definition and creation of semBouton */
  osSemaphoreStaticDef(semBouton, &semBoutonControlBlock);
  semBoutonHandle = osSemaphoreCreate(osSemaphore(semBouton), 1);

  /* USER CODE BEGIN RTOS_SEMAPHORES */

  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* definition and creation of debugQueue */
  osMessageQStaticDef(debugQueue, 16, DebugMsg_t, debugQueueBuffer, &debugQueueControlBlock);
  debugQueueHandle = osMessageCreate(osMessageQ(debugQueue), NULL);

  /* definition and creation of mesureQueue */
  osMessageQStaticDef(mesureQueue, 32, Mesure_t, mesureQueueBuffer, &mesureQueueControlBlock);
  mesureQueueHandle = osMessageCreate(osMessageQ(mesureQueue), NULL);

  /* USER CODE BEGIN RTOS_QUEUES */

  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* definition and creation of defaultTask */
  osThreadDef(defaultTask, StartDefaultTask, osPriorityNormal, 0, 256);
  defaultTaskHandle = osThreadCreate(osThread(defaultTask), NULL);

  /* definition and creation of masterTask */
  osThreadDef(masterTask, StartMasterTask, osPriorityAboveNormal, 0, 256);
  masterTaskHandle = osThreadCreate(osThread(masterTask), NULL);

  /* definition and creation of acquisitionTask */
  osThreadDef(acquisitionTask, StartAquisitionTask, osPriorityHigh, 0, 256);
  acquisitionTaskHandle = osThreadCreate(osThread(acquisitionTask), NULL);

  /* definition and creation of heartbeatTask */
  osThreadDef(heartbeatTask, StartHeartbeatTask, osPriorityLow, 0, 256);
  heartbeatTaskHandle = osThreadCreate(osThread(heartbeatTask), NULL);

  /* definition and creation of broadcastTask */
  osThreadDef(broadcastTask, StartBroadcastTask, osPriorityNormal, 0, 512);
  broadcastTaskHandle = osThreadCreate(osThread(broadcastTask), NULL);

  /* definition and creation of debugTask */
  osThreadDef(debugTask, StartDebugTask, osPriorityBelowNormal, 0, 256);
  debugTaskHandle = osThreadCreate(osThread(debugTask), NULL);

  /* definition and creation of listenTask */
  osThreadDef(listenTask, StartListenTask, osPriorityNormal, 0, 512);
  listenTaskHandle = osThreadCreate(osThread(listenTask), NULL);

  /* definition and creation of traitementTask */
  osThreadDef(traitementTask, StartTraitementTask, osPriorityAboveNormal, 0, 512);
  traitementTaskHandle = osThreadCreate(osThread(traitementTask), NULL);

  /* definition and creation of serveurTask */
  osThreadDef(serveurTask, StartServeurTask, osPriorityNormal, 0, 512);
  serveurTaskHandle = osThreadCreate(osThread(serveurTask), NULL);

  /* definition and creation of clientTask */
  osThreadDef(clientTask, StartClientTask, osPriorityNormal, 0, 512);
  clientTaskHandle = osThreadCreate(osThread(clientTask), NULL);

  /* definition and creation of rtcTask */
  osThreadDef(rtcTask, StartRTCTask, osPriorityBelowNormal, 0, 512);
  rtcTaskHandle = osThreadCreate(osThread(rtcTask), NULL);

  /* USER CODE BEGIN RTOS_THREADS */
  /* USER CODE END RTOS_THREADS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
	while (1)
	{
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	}
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure LSE Drive Capability
  */
  HAL_PWR_EnableBkUpAccess();

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 96;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Activate the Over-Drive mode
  */
  if (HAL_PWREx_EnableOverDrive() != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = ADC_SCAN_ENABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
  hadc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T2_TRGO;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 3;
  hadc1.Init.DMAContinuousRequests = ENABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_6;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_144CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_5;
  sConfig.Rank = ADC_REGULAR_RANK_2;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_4;
  sConfig.Rank = ADC_REGULAR_RANK_3;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.Timing = 0x20303E5D;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 95;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 9999;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief USART3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART3_UART_Init(void)
{

  /* USER CODE BEGIN USART3_Init 0 */

  /* USER CODE END USART3_Init 0 */

  /* USER CODE BEGIN USART3_Init 1 */

  /* USER CODE END USART3_Init 1 */
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  huart3.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart3.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART3_Init 2 */

  /* USER CODE END USART3_Init 2 */

}

/**
  * @brief USB_OTG_FS Initialization Function
  * @param None
  * @retval None
  */
static void MX_USB_OTG_FS_PCD_Init(void)
{

  /* USER CODE BEGIN USB_OTG_FS_Init 0 */

  /* USER CODE END USB_OTG_FS_Init 0 */

  /* USER CODE BEGIN USB_OTG_FS_Init 1 */

  /* USER CODE END USB_OTG_FS_Init 1 */
  hpcd_USB_OTG_FS.Instance = USB_OTG_FS;
  hpcd_USB_OTG_FS.Init.dev_endpoints = 6;
  hpcd_USB_OTG_FS.Init.speed = PCD_SPEED_FULL;
  hpcd_USB_OTG_FS.Init.dma_enable = DISABLE;
  hpcd_USB_OTG_FS.Init.phy_itface = PCD_PHY_EMBEDDED;
  hpcd_USB_OTG_FS.Init.Sof_enable = ENABLE;
  hpcd_USB_OTG_FS.Init.low_power_enable = DISABLE;
  hpcd_USB_OTG_FS.Init.lpm_enable = DISABLE;
  hpcd_USB_OTG_FS.Init.vbus_sensing_enable = ENABLE;
  hpcd_USB_OTG_FS.Init.use_dedicated_ep1 = DISABLE;
  if (HAL_PCD_Init(&hpcd_USB_OTG_FS) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USB_OTG_FS_Init 2 */

  /* USER CODE END USB_OTG_FS_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA2_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA2_Stream0_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, LD1_Pin|LD3_Pin|LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(USB_PowerSwitchOn_GPIO_Port, USB_PowerSwitchOn_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : USER_Btn_Pin */
  GPIO_InitStruct.Pin = USER_Btn_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(USER_Btn_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : LD1_Pin LD3_Pin LD2_Pin */
  GPIO_InitStruct.Pin = LD1_Pin|LD3_Pin|LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : USB_PowerSwitchOn_Pin */
  GPIO_InitStruct.Pin = USB_PowerSwitchOn_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(USB_PowerSwitchOn_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : USB_OverCurrent_Pin */
  GPIO_InitStruct.Pin = USB_OverCurrent_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(USB_OverCurrent_GPIO_Port, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* Bouton B1 : réveille masterTask.
   Dans une interruption, on utilise toujours la version ...FromISR. */

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
	BaseType_t reveil = pdFALSE;

	if (GPIO_Pin == USER_Btn_Pin)
	{
		xSemaphoreGiveFromISR(semBoutonHandle, &reveil);
		portYIELD_FROM_ISR(reveil);   /* bascule tout de suite sur masterTask si besoin */
	}
}

/* Fin d'un transfert DMA (X, Y, Z convertis) : 100 fois par seconde */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
	if (hadc->Instance == ADC1)
	{
		nbConvDma++;
		dmaConvComplete = 1U;
	}
}

/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartDefaultTask */
/**
 * @brief  Function implementing the defaultTask thread.
 * @param  argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void const * argument)
{
  /* init code for LWIP */
  MX_LWIP_Init();
  /* USER CODE BEGIN 5 */
	Debug_EnvoyerMessage("defaultTask", "LwIP initialise");
	reseauPret = 1U;   /* les tâches réseau peuvent démarrer */

	vTaskDelete(NULL); // travail terminé : la tâche se supprime elle-même

	for(;;)
	{

		osDelay(1000);   /* LwIP tourne dans sa propre tâche : rien à faire ici */

	}

  /* USER CODE END 5 */
}

/* USER CODE BEGIN Header_StartMasterTask */
/**
 * @brief Function implementing the masterTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartMasterTask */
void StartMasterTask(void const * argument)
{
  /* USER CODE BEGIN StartMasterTask */
	for (;;)
	{
		xSemaphoreTake(semBoutonHandle, portMAX_DELAY);   /* dort jusqu'à un appui sur B1 */

		if (systemeEnMarche == 0U)
		{
			systemeEnMarche = 1U;
			HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, GPIO_PIN_RESET);   /* LED rouge éteinte */
			Debug_EnvoyerMessage("masterTask", "Systeme en marche");
		}
		else
		{
			systemeEnMarche = 0U;
			HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, GPIO_PIN_SET);     /* LED rouge allumée */
			Debug_EnvoyerMessage("masterTask", "Systeme en pause");
		}
	}
  /* USER CODE END StartMasterTask */
}

/* USER CODE BEGIN Header_StartAquisitionTask */
/**
 * @brief Function implementing the acquisitionTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartAquisitionTask */
void StartAquisitionTask(void const * argument)
{
  /* USER CODE BEGIN StartAquisitionTask */
	Mesure_t mesure;

	/* Démarre une seule fois : TIM2 déclenche l'ADC à 100 Hz,
	   le DMA (circulaire) remplit adcBuffer en continu */
	HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adcBuffer, ADC_NB_VOIES);
	HAL_TIM_Base_Start(&htim2);
	Debug_EnvoyerMessage("acquisition", "ADC 100 Hz demarre");

	for (;;)
	{
		/* Nouvelle mesure X, Y, Z : on l'envoie au traitement */
		if ((systemeEnMarche != 0U) && (dmaConvComplete != 0U))
		{
			dmaConvComplete = 0U;
			mesure.x = adcBuffer[0];
			mesure.y = adcBuffer[1];
			mesure.z = adcBuffer[2];
			xQueueSend(mesureQueueHandle, &mesure, 0);   /* 0 = n'attend pas si pleine */
		}

		osDelay(5);   /* 5 ms < 10 ms entre deux mesures : aucune perdue */
	}
  /* USER CODE END StartAquisitionTask */
}

/* USER CODE BEGIN Header_StartHeartbeatTask */
/**
 * @brief Function implementing the heartbeatTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartHeartbeatTask */
void StartHeartbeatTask(void const * argument)
{
  /* USER CODE BEGIN StartHeartbeatTask */
	uint32_t beatCount = 0U;
	char buf[80];

	for(;;)
	{
		HAL_GPIO_TogglePin(LD1_GPIO_Port, LD1_Pin);
		beatCount++;
		if ((beatCount % 10U) == 0U)
		{
			snprintf(buf, sizeof(buf), "Heartbeat actif (%lu s)", (unsigned long)(beatCount / 2U));
			Debug_EnvoyerMessage("heartbeatTask", buf);
		}
		osDelay(500);
	}
  /* USER CODE END StartHeartbeatTask */
}

/* USER CODE BEGIN Header_StartBroadcastTask */
/**
 * @brief Function implementing the broadcastTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartBroadcastTask */
void StartBroadcastTask(void const * argument)
{
  /* USER CODE BEGIN StartBroadcastTask */
	/* 1. Attend que LwIP soit initialisé par defaultTask */
	while (reseauPret == 0U)
	{
		osDelay(100);
	}

	/* 2. Crée la connexion UDP une seule fois */
	if (Broadcast_Init() != BROADCAST_OK)
	{
		Debug_EnvoyerMessage("broadcast", "Erreur creation netconn");
	}

	/* 3. Toutes les 30 s, si le système est en marche : message de présence */
	for (;;)
	{
		if (systemeEnMarche != 0U)
		{
			if (Broadcast_Envoyer() == BROADCAST_OK)
			{
				Debug_EnvoyerMessage("broadcast", "Presence envoyee");
			}
			else
			{
				Debug_EnvoyerMessage("broadcast", "Erreur envoi presence");
			}
		}
		osDelay(BROADCAST_PERIODE_MS);
	}
  /* USER CODE END StartBroadcastTask */
}

/* USER CODE BEGIN Header_StartDebugTask */
/**
 * @brief Function implementing the debugTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartDebugTask */
void StartDebugTask(void const * argument)
{
  /* USER CODE BEGIN StartDebugTask */
	DebugMsg_t msg;
	char ligne[120];
	const char titre[] = "\r\n--- Debug UART demarre ---\r\n";

	HAL_UART_Transmit(&huart3, (uint8_t *)titre, strlen(titre), 100);

	for (;;)
	{
		/* Attend un message des autres tâches (bloquée tant que la queue est vide) */
		xQueueReceive(debugQueueHandle, &msg, portMAX_DELAY);

		snprintf(ligne, sizeof(ligne), "[%lu ms][%s] %s\r\n",
				(unsigned long)xTaskGetTickCount(), msg.source, msg.texte);

		/* Seule tâche qui touche l'UART : pas besoin de mutex */
		HAL_UART_Transmit(&huart3, (uint8_t *)ligne, strlen(ligne), 100);
	}
  /* USER CODE END StartDebugTask */
}

/* USER CODE BEGIN Header_StartListenTask */
/**
 * @brief Function implementing the listenTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartListenTask */
void StartListenTask(void const * argument)
{
  /* USER CODE BEGIN StartListenTask */
	ip4_addr_t ip;
	char ipTexte[16];
	char buf[80];
	uint8_t tableVidee = 0U;

	/* Attend que LwIP soit prêt, comme broadcastTask */
	while (reseauPret == 0U)
	{
		osDelay(100);
	}
	Ecoute_Init();
	Debug_EnvoyerMessage("ecoute", "Ecoute port 12345 demarree");

	for (;;)
	{
		/* En pause (masterTask) : on vide la table une fois, puis on attend */
		if (systemeEnMarche == 0U)
		{
			if (tableVidee == 0U)
			{
				Table_Vider();
				Debug_EnvoyerMessage("ecoute", "Pause : table des cartes videe");
				tableVidee = 1U;
			}
			osDelay(100);
			continue;
		}
		tableVidee = 0U;

		/* Une présence reçue : nouvelle carte ? */
		if (Ecoute_Recevoir(&ip))
		{
			ip4addr_ntoa_r(&ip, ipTexte, sizeof(ipTexte));
			snprintf(buf, sizeof(buf), "Nouvelle carte %s", ipTexte);
			Debug_EnvoyerMessage("ecoute", buf);
		}

		/* Retire et affiche chaque carte muette depuis 1 min 30 */
		while (Table_Purger(&ip))
		{
			ip4addr_ntoa_r(&ip, ipTexte, sizeof(ipTexte));
			snprintf(buf, sizeof(buf), "Carte %s retiree (muette 1 min 30)", ipTexte);
			Debug_EnvoyerMessage("ecoute", buf);
		}
	}
  /* USER CODE END StartListenTask */
}

/* USER CODE BEGIN Header_StartTraitementTask */
/**
 * @brief Function implementing the traitemenTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartTraitementTask */
void StartTraitementTask(void const * argument)
{
  /* USER CODE BEGIN StartTraitementTask */
	Mesure_t m;

	/* Moyenne glissante : les 10 dernières mesures de chaque axe (en mV) */
	float    histo[3][MOY_GLISSANTE_N] = {{0.0f}};
	float    sommeGliss[3] = {0.0f, 0.0f, 0.0f};
	uint32_t iGliss = 0U;
	uint32_t nbDansFiltre = 0U;

	/* RMS : somme et somme des carrés sur la fenêtre de 1 s */
	float    somme[3]       = {0.0f, 0.0f, 0.0f};
	float    sommeCarres[3] = {0.0f, 0.0f, 0.0f};
	uint32_t nbMesures = 0U;

	/* Les 60 dernières normes (1 par seconde), dans un tableau tournant */
	uint32_t normes[HISTO_RMS_S] = {0U};
	uint32_t iNorme = 0U;

	char buf[80];
	uint8_t  remisAZero = 0U;

	for (;;)
	{
		/* 1. Attend la mesure suivante (100 ms max pour voir la pause) */
		if (xQueueReceive(mesureQueueHandle, &m, 100) != pdPASS)
		{
			/* Plus de mesures = système en pause : on remet tout à zéro, une seule fois */
			if ((systemeEnMarche == 0U) && (remisAZero == 0U))
			{
				memset(histo, 0, sizeof(histo));
				memset(sommeGliss, 0, sizeof(sommeGliss));
				memset(somme, 0, sizeof(somme));
				memset(sommeCarres, 0, sizeof(sommeCarres));
				memset(normes, 0, sizeof(normes));
				iGliss = 0U;
				nbDansFiltre = 0U;
				nbMesures = 0U;
				iNorme = 0U;
				rmsMax60 = 0U;
				alerteLocale = 0U;
				remisAZero = 1U;
				Debug_EnvoyerMessage("traitement", "Pause : RMS et alerte remis a zero");
			}
			continue;
		}
		remisAZero = 0U;   /* mesures reçues : prêt à remettre à zéro à la prochaine pause */

		/* 2. Conversion en mV */
		float mv[3] = { m.x * ADC_VERS_MV, m.y * ADC_VERS_MV, m.z * ADC_VERS_MV };

		for (int a = 0; a < 3; a++)
		{
			/* 3. Moyenne glissante : on retire la plus vieille valeur, on ajoute la nouvelle */
			sommeGliss[a] -= histo[a][iGliss];
			histo[a][iGliss] = mv[a];
			sommeGliss[a] += mv[a];
		}
		iGliss = (iGliss + 1U) % MOY_GLISSANTE_N;

		/* Le filtre n'est valable qu'une fois rempli (10 premières mesures) */
		if (nbDansFiltre < MOY_GLISSANTE_N)
		{
			nbDansFiltre++;
			continue;
		}

		for (int a = 0; a < 3; a++)
		{
			/* 4. Valeur filtrée : on cumule elle et son carré */
			float filtre = sommeGliss[a] / (float)MOY_GLISSANTE_N;
			somme[a]       += filtre;
			sommeCarres[a] += filtre * filtre;
		}
		nbMesures++;

		/* 5. Toutes les 100 mesures (1 s) : RMS des variations par axe, et norme.
			      On retire la moyenne de la seconde (= la position de repos et la gravité) :
			      RMS = racine( moyenne des carrés - carré de la moyenne ) */
		if (nbMesures >= FENETRE_RMS)
		{
			float rms[3];
			for (int a = 0; a < 3; a++)
			{
				float moy  = somme[a] / (float)FENETRE_RMS;
				float var  = (sommeCarres[a] / (float)FENETRE_RMS) - (moy * moy);
				rms[a] = (var > 0.0f) ? sqrtf(var) : 0.0f;   /* var < 0 possible par arrondi */
			}
			float norme = sqrtf(rms[0] * rms[0] + rms[1] * rms[1] + rms[2] * rms[2]);
			norme = norme * 1000.0f / MV_PAR_G;   /* mV -> milli-g */

			/* 6. Max des 60 dernières secondes : on remplace la plus vieille norme */
			normes[iNorme] = (uint32_t)norme;
			iNorme = (iNorme + 1U) % HISTO_RMS_S;

			uint32_t max = 0U;
			for (uint32_t k = 0U; k < HISTO_RMS_S; k++)
			{
				if (normes[k] > max) max = normes[k];
			}
			rmsMax60 = max;

			/* 7. Seuil local : secousse si le max dépasse le seuil */
			alerteLocale = (max > SEUIL_ALERTE_MG) ? 1U : 0U;

			snprintf(buf, sizeof(buf), "RMS X=%u Y=%u Z=%u norme=%u max60=%lu %s",
					(unsigned)rms[0], (unsigned)rms[1], (unsigned)rms[2],
					(unsigned)norme, (unsigned long)max,
					(alerteLocale != 0U) ? "ALERTE" : "normal");
			Debug_EnvoyerMessage("traitement", buf);

			/* nouvelle fenêtre de 1 s */
			for (int a = 0; a < 3; a++)
			{
				somme[a] = 0.0f;
				sommeCarres[a] = 0.0f;
			}
			nbMesures = 0U;
		}
	}
  /* USER CODE END StartTraitementTask */
}

/* USER CODE BEGIN Header_StartServeurTask */
/**
 * @brief Function implementing the serveurTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartServeurTask */
void StartServeurTask(void const * argument)
{
  /* USER CODE BEGIN StartServeurTask */
	struct netconn *client;
	char buf[80];

	/* Attend que LwIP soit prêt, comme les autres tâches réseau */
	while (reseauPret == 0U)
	{
		osDelay(100);
	}
	Serveur_Init();
	Debug_EnvoyerMessage("serveur", "Serveur TCP port 12345 demarre");

	for (;;)
	{
		/* 1. Dort jusqu'à ce qu'une carte se connecte */
		client = Serveur_Attendre();
		if (client == NULL) continue;

		/* 2. Lit les valeurs MAINTENANT (après la connexion) et répond */
		Serveur_Repondre(client, rmsMax60, alerteLocale, systemeEnMarche);

		if (systemeEnMarche)
		{
			snprintf(buf, sizeof(buf), "Donnees envoyees (Norme RMS=%lu)", (unsigned long)rmsMax60);
			Debug_EnvoyerMessage("serveur", buf);
		}
	}
  /* USER CODE END StartServeurTask */
}

/* USER CODE BEGIN Header_StartClientTask */
/**
 * @brief Function implementing the clientTask thread.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartClientTask */
void StartClientTask(void const * argument)
{
  /* USER CODE BEGIN StartClientTask */
	ip4_addr_t ips[NB_NOEUDS_MAX];
	uint32_t   rms;
	uint8_t    alerte;
	char       ipTexte[16];
	char       buf[80];
	int        nb;

	/* 1. Attend que LwIP soit prêt */
	while (reseauPret == 0U)
	{
		osDelay(100);
	}

	for (;;)
	{
		/* 2. Toutes les 60 s, seulement si le système est en marche */
		osDelay(CLIENT_PERIODE_MS);
		if (systemeEnMarche == 0U) continue;

		/* 3. Copie la liste des cartes connues (sous mutex, dans la lib) */
		nb = Table_Copier(ips, NB_NOEUDS_MAX);
		snprintf(buf, sizeof(buf), "Synchronisation avec %d carte(s)", nb);
		Debug_EnvoyerMessage("client", buf);

		/* 4. Interroge chaque carte une par une */
		for (int i = 0; i < nb; i++)
		{
			ip4addr_ntoa_r(&ips[i], ipTexte, sizeof(ipTexte));
			if (Client_Demander(&ips[i], &rms, &alerte) == BROADCAST_OK)
			{
				snprintf(buf, sizeof(buf), "%s : Norme RMS=%lu mg %s",
						ipTexte, (unsigned long)rms, (alerte != 0U) ? "ALERTE" : "normal");
			}
			else
			{
				snprintf(buf, sizeof(buf), "%s : pas de reponse", ipTexte);
			}
			Debug_EnvoyerMessage("client", buf);
		}
	}
  /* USER CODE END StartClientTask */
}

/* USER CODE BEGIN Header_StartRTCTask */
/**
* @brief Function implementing the rtcTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartRTCTask */
void StartRTCTask(void const * argument)
{
  /* USER CODE BEGIN StartRTCTask */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END StartRTCTask */
}

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x0;
  MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
  MPU_InitStruct.SubRegionDisable = 0x87;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
	__disable_irq();
	while (1)
	{
	}
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
