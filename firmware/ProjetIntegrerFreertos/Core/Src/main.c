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
#include <stdio.h>
#include <string.h>
#include "broadcast.h"
#include "lwip/ip4_addr.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct
{
  char source[16];
  char texte[80];
} DebugMsg_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define SYSTEME_EN_MARCHE 1U
#define RESEAU_PRET       2U
#define ADC_NB_VOIES      3U
#define DEBUG_QUEUE_LEN   16U
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart3;

PCD_HandleTypeDef hpcd_USB_OTG_FS;

/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for masterTask */
osThreadId_t masterTaskHandle;
const osThreadAttr_t masterTask_attributes = {
  .name = "masterTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* Definitions for acquisitionTask */
osThreadId_t acquisitionTaskHandle;
const osThreadAttr_t acquisitionTask_attributes = {
  .name = "acquisitionTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for heartbeatTask */
osThreadId_t heartbeatTaskHandle;
const osThreadAttr_t heartbeatTask_attributes = {
  .name = "heartbeatTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for broadcastTask */
osThreadId_t broadcastTaskHandle;
const osThreadAttr_t broadcastTask_attributes = {
  .name = "broadcastTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for debugTask */
osThreadId_t debugTaskHandle;
const osThreadAttr_t debugTask_attributes = {
  .name = "debugTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityBelowNormal,
};
/* Definitions for listenningTask */
osThreadId_t listenningTaskHandle;
const osThreadAttr_t listenningTask_attributes = {
  .name = "listenningTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for listenningQueue */
osMessageQueueId_t listenningQueueHandle;
const osMessageQueueAttr_t listenningQueue_attributes = {
  .name = "listenningQueue"
};
/* USER CODE BEGIN PV */
static osEventFlagsId_t etatSysteme;
static osSemaphoreId_t btnSem;
static osMessageQueueId_t debugQueue;
static osMutexId_t uartMutex;
static osMutexId_t lwipMutex;

static uint16_t adcBuffer[ADC_NB_VOIES];
static volatile uint8_t dmaConvComplete = 0U;
static volatile uint16_t dernierAx = 0U;
static volatile uint16_t dernierAy = 0U;
static volatile uint16_t dernierAz = 0U;
static volatile uint32_t nbConvDma = 0U;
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
void StartDefaultTask(void *argument);
void StartMasterTask(void *argument);
void StartAquisitionTask(void *argument);
void StartHeartbeatTask(void *argument);
void StartBroadcastTask(void *argument);
void StartDebugTask(void *argument);
void StartListenningTask(void *argument);

/* USER CODE BEGIN PFP */
static void Debug_EnvoyerMessage(const char *source, const char *texte);
static void UART_EnvoyerLigne(const char *ligne);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void Debug_EnvoyerMessage(const char *source, const char *texte)
{
  DebugMsg_t msg;

  if (debugQueue == NULL || source == NULL || texte == NULL)
  {
    return;
  }

  snprintf(msg.source, sizeof(msg.source), "%s", source);
  snprintf(msg.texte, sizeof(msg.texte), "%s", texte);
  (void)osMessageQueuePut(debugQueue, &msg, 0U, 0U);
}

static void UART_EnvoyerLigne(const char *ligne)
{
  size_t len;

  if (ligne == NULL)
  {
    return;
  }

  len = strlen(ligne);
  if (len == 0U)
  {
    return;
  }

  if (uartMutex != NULL)
  {
    if (osMutexAcquire(uartMutex, 100U) == osOK)
    {
      (void)HAL_UART_Transmit(&huart3, (uint8_t *)ligne, (uint16_t)len, 100U);
      (void)osMutexRelease(uartMutex);
    }
  }
  else
  {
    (void)HAL_UART_Transmit(&huart3, (uint8_t *)ligne, (uint16_t)len, 100U);
  }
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
  /* USER CODE BEGIN 2 */

  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  uartMutex = osMutexNew(NULL);
  if (uartMutex == NULL)
  {
    Error_Handler();
  }
  lwipMutex = osMutexNew(NULL);
  if (lwipMutex == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  btnSem = osSemaphoreNew(1, 0, NULL);
  if (btnSem == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of listenningQueue */
  listenningQueueHandle = osMessageQueueNew (8, sizeof(MessageListenning_t), &listenningQueue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  debugQueue = osMessageQueueNew(DEBUG_QUEUE_LEN, sizeof(DebugMsg_t), NULL);
  if (debugQueue == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* creation of masterTask */
  masterTaskHandle = osThreadNew(StartMasterTask, NULL, &masterTask_attributes);

  /* creation of acquisitionTask */
  acquisitionTaskHandle = osThreadNew(StartAquisitionTask, NULL, &acquisitionTask_attributes);

  /* creation of heartbeatTask */
  heartbeatTaskHandle = osThreadNew(StartHeartbeatTask, NULL, &heartbeatTask_attributes);

  /* creation of broadcastTask */
  broadcastTaskHandle = osThreadNew(StartBroadcastTask, NULL, &broadcastTask_attributes);

  /* creation of debugTask */
  debugTaskHandle = osThreadNew(StartDebugTask, NULL, &debugTask_attributes);

  /* creation of listenningTask */
  listenningTaskHandle = osThreadNew(StartListenningTask, NULL, &listenningTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  etatSysteme = osEventFlagsNew(NULL);
  if (etatSysteme == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_EVENTS */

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
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == USER_Btn_Pin && btnSem != NULL)
  {
    osSemaphoreRelease(btnSem);
  }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if (hadc->Instance == ADC1)
  {
    HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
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
void StartDefaultTask(void *argument)
{
  /* init code for LWIP */
  MX_LWIP_Init();
  /* USER CODE BEGIN 5 */
  Debug_EnvoyerMessage("defaultTask", "LWIP initialise");
   osEventFlagsSet(etatSysteme, RESEAU_PRET);   /* LwIP est prêt */

   for(;;)
   {
     osMutexAcquire(lwipMutex, osWaitForever);  /* LwIP à nous seuls  */
     MX_LWIP_Process();       /* lit les trames reçues, répond au ping */
     osMutexRelease(lwipMutex);                 /* on le rend         */
     osDelay(5);                                /* toutes les 5 ms    */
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
void StartMasterTask(void *argument)
{
  /* USER CODE BEGIN StartMasterTask */
  for (;;)
  {
    if (osSemaphoreAcquire(btnSem, osWaitForever) == osOK)
    {
      if ((osEventFlagsGet(etatSysteme) & SYSTEME_EN_MARCHE) == 0)
      {
        osEventFlagsSet(etatSysteme, SYSTEME_EN_MARCHE);
        HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, GPIO_PIN_RESET);
        Debug_EnvoyerMessage("masterTask", "Systeme en marche");
      }
      else
      {
        osEventFlagsClear(etatSysteme, SYSTEME_EN_MARCHE);
        HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, GPIO_PIN_SET);
        Debug_EnvoyerMessage("masterTask", "Systeme en pause");
      }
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
void StartAquisitionTask(void *argument)
{
  /* USER CODE BEGIN StartAquisitionTask */
  uint8_t dmaActif = 0U;
  uint32_t lastLogTick = 0U;
  char buf[80];

  for (;;)
  {
    osEventFlagsWait(etatSysteme, SYSTEME_EN_MARCHE, osFlagsWaitAny | osFlagsNoClear, osWaitForever);

    if (dmaActif == 0U)
    {
      dmaConvComplete = 0U;
      if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adcBuffer, ADC_NB_VOIES) == HAL_OK)
      {
        HAL_TIM_Base_Start(&htim2);
        dmaActif = 1U;
        lastLogTick = osKernelGetTickCount();
        Debug_EnvoyerMessage("acquisitionTask", "Acquisition DMA 100 Hz demarree");
      }
    }

    while ((osEventFlagsGet(etatSysteme) & SYSTEME_EN_MARCHE) != 0U)
    {
      if (dmaConvComplete != 0U)
      {
        dmaConvComplete = 0U;
        dernierAx = adcBuffer[0];
        dernierAy = adcBuffer[1];
        dernierAz = adcBuffer[2];
      }

      if ((osKernelGetTickCount() - lastLogTick) >= 1000U)
      {
        lastLogTick = osKernelGetTickCount();
        snprintf(buf, sizeof(buf), "X=%u Y=%u Z=%u conv=%lu",
                 (unsigned int)dernierAx,
                 (unsigned int)dernierAy,
                 (unsigned int)dernierAz,
                 (unsigned long)nbConvDma);
        Debug_EnvoyerMessage("acquisitionTask", buf);
      }

      osDelay(5);
    }

    if (dmaActif != 0U)
    {
      HAL_TIM_Base_Stop(&htim2);
      HAL_ADC_Stop_DMA(&hadc1);
      dmaActif = 0U;
      Debug_EnvoyerMessage("acquisitionTask", "Acquisition DMA arretee");
    }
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
void StartHeartbeatTask(void *argument)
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
void StartBroadcastTask(void *argument)
{
  /* USER CODE BEGIN StartBroadcastTask */
	  int initFait = 0;
	  char buf[48];

	  for(;;)
	  {
	    /* Attend LwIP prêt ET système en marche */
	    osEventFlagsWait(etatSysteme, RESEAU_PRET | SYSTEME_EN_MARCHE,
	                     osFlagsWaitAll | osFlagsNoClear, osWaitForever);

	    if (!initFait) {
	      if (Broadcast_Init(lwipMutex) != BROADCAST_OK) {
	        Debug_EnvoyerMessage("broadcastTask", "Erreur creation PCB UDP");
	        osDelay(1000);
	        continue;
	      }
	      initFait = 1;
	    }

	    uint32_t prochainEnvoi = osKernelGetTickCount();

	    while ((osEventFlagsGet(etatSysteme) & SYSTEME_EN_MARCHE) != 0U)
	    {
	      int r = Broadcast_Envoyer();

	      if (r == BROADCAST_ERR_LIEN) {
	        Debug_EnvoyerMessage("broadcastTask", "Cable debranche, nouvel essai dans 1 s");
	        osDelay(1000);
	        prochainEnvoi = osKernelGetTickCount();
	        continue;
	      }

	      snprintf(buf, sizeof(buf), r == BROADCAST_OK ? "Presence envoyee"
	                                                   : "Erreur envoi (%d)", r);
	      Debug_EnvoyerMessage("broadcastTask", buf);

	      prochainEnvoi += BROADCAST_PERIODE_MS;
	      osDelayUntil(prochainEnvoi);     /* 30 s pile, sans dérive */
	    }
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
void StartDebugTask(void *argument)
{
  /* USER CODE BEGIN StartDebugTask */
  DebugMsg_t msg;
  char ligne[112];

  UART_EnvoyerLigne("\r\n--- Debug UART demarre ---\r\n");

  for(;;)
  {
    if (osMessageQueueGet(debugQueue, &msg, NULL, osWaitForever) == osOK)
    {
      snprintf(ligne, sizeof(ligne), "[%lu ms][%s] %s\r\n",
               (unsigned long)osKernelGetTickCount(),
               msg.source,
               msg.texte);
      UART_EnvoyerLigne(ligne);
    }
  }
  /* USER CODE END StartDebugTask */
}

/* USER CODE BEGIN Header_StartListenningTask */
/**
* @brief Function implementing the listenningTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartListenningTask */
void StartListenningTask(void *argument)
{
  /* USER CODE BEGIN StartListenningTask */
	  MessageListenning_t msg;
	  Noeud_t noeud;
	  Noeud_t retires[NB_NOEUDS_MAX];
	  ip4_addr_t ip;
	  char ipTexte[16];
	  char buf[80];
	  int r, nb, i;

	  /* Attend que LwIP soit prêt */
	  osEventFlagsWait(etatSysteme, RESEAU_PRET, osFlagsWaitAny | osFlagsNoClear, osWaitForever);

	  while (Ecoute_Init(lwipMutex, listenningQueueHandle) != BROADCAST_OK)
	  {
	    Debug_EnvoyerMessage("listenTask", "Erreur init ecoute UDP");
	    osDelay(1000);
	  }
	  Debug_EnvoyerMessage("listenTask", "Ecoute des presences demarree");

	  for(;;)
	  {
	    /* Attend un message au plus 1 s (puis purge quand même) */
	    if (osMessageQueueGet(listenningQueueHandle, &msg, NULL, LISTEN_QUEUE_TIMEOUT_MS) == osOK)
	    {
	      r = Ecoute_TraiterMessage(&msg, &noeud);
	      if (r == ECOUTE_NOUVEAU)
	      {
	        ip4_addr_set_u32(&ip, noeud.ip);
	        ip4addr_ntoa_r(&ip, ipTexte, sizeof(ipTexte));
	        snprintf(buf, sizeof(buf), "Nouveau noeud %s (%s)", ipTexte, noeud.id);
	        Debug_EnvoyerMessage("listenTask", buf);
	      }
	      else if (r == ECOUTE_ERR_PLEIN)
	      {
	        Debug_EnvoyerMessage("listenTask", "Table pleine, noeud ignore");
	      }
	    }

	    /* Retire les cartes muettes depuis 1 min 30 */
	    nb = Table_Purger(retires, NB_NOEUDS_MAX);
	    for (i = 0; i < nb && i < (int)NB_NOEUDS_MAX; i++)
	    {
	      ip4_addr_set_u32(&ip, retires[i].ip);
	      ip4addr_ntoa_r(&ip, ipTexte, sizeof(ipTexte));
	      snprintf(buf, sizeof(buf), "Noeud %s (%s) retire (muet 90 s)", ipTexte, retires[i].id);
	      Debug_EnvoyerMessage("listenTask", buf);
	    }
	  }
  /* USER CODE END StartListenningTask */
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
