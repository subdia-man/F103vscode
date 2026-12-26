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
#include "usb_device.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "usbd_cdc_if.h"
#include "FileUIDGenerator.hpp"
#include "ButtonControl.hpp"
#include "LcdExplorer.hpp"
#include "LcdKeyController.hpp"
#include "ButtonDrawerAnimator.hpp"
#include "NoFsStorage.hpp"
#include "CDCExchangeProtocol/CDCProtocolTransceiver.hpp"
#include "MCP2515CAN.hpp"
#include "KLineInterfaceRespondent.hpp"
#include "OBDIICanInterfaceRespondent.hpp"
#include "OBDIIProtocolArbiter.hpp"
#include "Elm327BleRespondent.hpp"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
SPI_HandleTypeDef hspi1;
SPI_HandleTypeDef hspi2;
SPI_HandleTypeDef hspi3;
DMA_HandleTypeDef hdma_spi1_tx;
UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

osThreadId defaultTaskHandle;
/* USER CODE BEGIN PV */
osThreadId cdcTxRxTaskHandle;
osThreadId cdcProcessTaskHandle;
osThreadId lcdProcessTaskHandle;
osThreadId kbdProcessTaskHandle;
osThreadId canProcessTaskHandle;
osThreadId klineProcessTaskHandle;
osThreadId bleProcessTaskHandle;

SemaphoreHandle_t xLcdSemaphore = NULL;

CDCProtocolTransceiver _cdcProtocolTransceiver;
LcdGraphics _lcdGraphics;
LcdOutStateMachine _lcdStateMachine;
LcdExplorer _lcdExplorer(_lcdStateMachine);
ButtonDrawerAnimator _ButtonDrawerAnimator (_lcdGraphics);

W25Q128Driver _flashDevice;
NoFsStorage _noFsStorage;
FileUIDGenerator _fileUidGenerator;
ButtonControl _buttonControl;
LcdKeyController _lcdKeyController(_lcdStateMachine, _buttonControl, _lcdExplorer);
MCP2515CAN _mcp2515Can;
ObdIIProtocolArbiter _obdProtocolArbiter;
OBDIICanInterfaceRespondent _oBDIICanInterfaceRespondent(_obdProtocolArbiter);
KLineInterfaceRespondent _kLineInterfaceRespondent(_obdProtocolArbiter);
Elm327BleRespondent _elm327BleRespondent(_obdProtocolArbiter);
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_SPI1_Init(void);
static void MX_SPI2_Init(void);
static void MX_SPI3_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
void StartDefaultTask(void const * argument);

/* USER CODE BEGIN PFP */
void StartCdcTxRxTask(void const * argument);
void StartCdcProcessTask(void const * argument);
void StartLcdProcessTask(void const * argument);
void StartKeyboardProcessTask(void const * argument);
void CanRxTask(void const * argument);
void KLineTask(void const * argument);
void BluetoothTask(void const * argument);

namespace {
constexpr TickType_t kStorageWaitTimeout = pdMS_TO_TICKS(10000);
constexpr TickType_t kStoragePollPeriod  = pdMS_TO_TICKS(10);
constexpr TickType_t kTesterTimeout      = pdMS_TO_TICKS(5000); // 5 c без запросов = тестер ушёл
constexpr TickType_t kCanRxWait          = pdMS_TO_TICKS(50);   // макс. ожидание прерывания CAN
}
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void) {

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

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
  MX_SPI1_Init();
  MX_SPI2_Init();
  MX_SPI3_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  _noFsStorage.Init();
  /* USER CODE END 2 */
  /* USER CODE BEGIN CALLBACKS */
  _noFsStorage.SetOnStorageUpdatedCallback(
    etl::delegate<void()>::create<LcdExplorer, &LcdExplorer::OnStorageUpdated>(_lcdExplorer)
  );
  /*_cdcProtocolTransceiver.SetConnectionCallback(
    CDCProtocolTransceiver::ConnectionCallback::create<LcdExplorer, &LcdExplorer::OnUsbConnectionChanged>(_lcdExplorer)
  );*/
  /* USER CODE END CALLBACKS */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* definition and creation of defaultTask */
  osThreadDef(defaultTask, StartDefaultTask, osPriorityNormal, 0, 128);
  defaultTaskHandle = osThreadCreate(osThread(defaultTask), NULL);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  osThreadDef(cdcTxRxTask, StartCdcTxRxTask, osPriorityNormal, 0, 512);
  cdcTxRxTaskHandle = osThreadCreate(osThread(cdcTxRxTask), NULL);

  osThreadDef(cdcProcessTask, StartCdcProcessTask, osPriorityNormal, 0, 1024);
  cdcProcessTaskHandle = osThreadCreate(osThread(cdcProcessTask), NULL);

  osThreadDef(lcdProcessTask, StartLcdProcessTask, osPriorityNormal, 0, 1024);
  lcdProcessTaskHandle = osThreadCreate(osThread(lcdProcessTask), NULL);

  osThreadDef(kbdProcessTask, StartKeyboardProcessTask, osPriorityNormal, 0, 512);
  kbdProcessTaskHandle = osThreadCreate(osThread(kbdProcessTask), NULL);

  osThreadDef(canRxTask, CanRxTask, osPriorityNormal, 0, 512);
  canProcessTaskHandle = osThreadCreate(osThread(canRxTask), NULL);

  osThreadDef(KLineTask, KLineTask, osPriorityNormal, 0, 512);
  klineProcessTaskHandle = osThreadCreate(osThread(KLineTask), NULL);

  osThreadDef(BluetoothTask, BluetoothTask, osPriorityNormal, 0, 512);
  bleProcessTaskHandle = osThreadCreate(osThread(BluetoothTask), NULL);
  
  /* USER CODE END RTOS_THREADS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1) {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void) {
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 25;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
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

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK) {
    Error_Handler();
  }

  /** Enables the Clock Security System
  */
  HAL_RCC_EnableCSS();
}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void) {

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_4;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK) {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief SPI2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI2_Init(void) {

  /* USER CODE BEGIN SPI2_Init 0 */

  /* USER CODE END SPI2_Init 0 */

  /* USER CODE BEGIN SPI2_Init 1 */

  /* USER CODE END SPI2_Init 1 */
  /* SPI2 parameter configuration*/
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi2) != HAL_OK) {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI2_Init 2 */

  /* USER CODE END SPI2_Init 2 */

}

/**
  * @brief SPI3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI3_Init(void) {

  /* USER CODE BEGIN SPI3_Init 0 */

  /* USER CODE END SPI3_Init 0 */

  /* USER CODE BEGIN SPI3_Init 1 */

  /* USER CODE END SPI3_Init 1 */
  /* SPI3 parameter configuration*/
  hspi3.Instance = SPI3;
  hspi3.Init.Mode = SPI_MODE_MASTER;
  hspi3.Init.Direction = SPI_DIRECTION_2LINES;
  hspi3.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi3.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi3.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi3.Init.NSS = SPI_NSS_SOFT;
  hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  hspi3.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi3.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi3.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi3.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi3) != HAL_OK) {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI3_Init 2 */

  /* USER CODE END SPI3_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 10400;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
}
/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void) {

  /* DMA controller clock enable */
  __HAL_RCC_DMA2_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA2_Stream3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void) {

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4
                          |GPIO_PIN_9|GPIO_PIN_15, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_12, GPIO_PIN_RESET);

  // LED
  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  // Keybd scan inputs 3-4
  /*Configure GPIO pins : PC14 PC15 */
  GPIO_InitStruct.Pin = GPIO_PIN_14|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  // Keybd scan outputs 1-4, flash CS, Lcd CS
  /*Configure GPIO pins : PA1 PA2 PA3 PA4
                           PA9 PA15 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_4
                          |GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  // Lcd Reset, Lcd DC, CAN CS
  /*Configure GPIO pins : PB0 PB1 PB12 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_12;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  // CAN Int
  /*Configure GPIO pin : PB13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  // Blurtooth UART Tx/Rx
  /*Configure GPIO pins : PB6 PB7 */
  GPIO_InitStruct.Pin = GPIO_PIN_6|GPIO_PIN_7;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  // Keybd row scan 1-2 inputs
  /*Configure GPIO pins : PB8 PB9 */
  GPIO_InitStruct.Pin = GPIO_PIN_8|GPIO_PIN_9;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* Configure PA6 as EXTI6 (Rising & Falling edge) for K-Line wakeup pulse */
  GPIO_InitStruct.Pin = GPIO_PIN_6;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* Enable EXTI9_5 interrupt (priority 5 is safe for FreeRTOS) */
  HAL_NVIC_SetPriority(EXTI9_5_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void const * argument) {
  /* init code for USB_DEVICE */
  MX_USB_DEVICE_Init();
  /* USER CODE BEGIN 5 */
  /* Infinite loop */
  for(;;) {
   HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
   osDelay(500);
  }
  /* USER CODE END 5 */
}

/* USER CODE BEGIN 6 */
extern "C" {
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName) {
  taskDISABLE_INTERRUPTS();
  for (;;);   // поставь сюда брейкпоинт: pcTaskName = имя виновника
}

void vApplicationMallocFailedHook(void) {
  taskDISABLE_INTERRUPTS();
  for (;;);   // брейкпоинт: куча кончилась
}
}

void StartCdcTxRxTask(void const * argument) {
  for(;;) {
    _cdcProtocolTransceiver.Transmit();
    osDelay(1); // Отдаём процессор другим задачам, пока нет данных на отправку
  }
}

void StartCdcProcessTask(void const * argument) {
  for(;;) {
    _cdcProtocolTransceiver.Process();
    osDelay(1); // Отдаём процессор, пока очередь приёма пуста
  }
}

void StartLcdProcessTask(void const * argument) {
  _lcdExplorer.Init();
  _lcdExplorer.SetArbiter(_obdProtocolArbiter);
  _lcdStateMachine.SetState(LcdOutState::SystemLoad); // <-- Start screen load
  _lcdExplorer.SetKeyController(_lcdKeyController);
  for(;;) {
    bool studioConn = _cdcProtocolTransceiver.IsConnected();
    bool viaWifi    = (_cdcProtocolTransceiver.GetActiveChannel() == CDCProtocolTransceiver::CHANNEL_UART);

    _lcdExplorer.SetConnectionFlag(CONN_USB,  studioConn && !viaWifi);
    _lcdExplorer.SetConnectionFlag(CONN_WIFI, studioConn && viaWifi);

    _lcdExplorer.ProcessLcdState();
    osDelay(2);
  }
}

void StartKeyboardProcessTask(void const * argument) {
  for(;;) {
    _lcdKeyController.Step();
    osDelay(5);
  }
}

void CanRxTask(void const* argument) {
    if (!_mcp2515Can.InitObdFilter()) {
        vTaskDelete(nullptr);
    }

    // Ожидание инициализации хранилища
    TickType_t waited = 0;
    while (!_noFsStorage.IsInit()) {
        vTaskDelay(kStoragePollPeriod);
        waited += kStoragePollPeriod;
        if (waited >= kStorageWaitTimeout) {
            // TODO: добавить в общую обработку и отображение ошибок
            vTaskDelete(nullptr);
            return;
        }
    }
    _oBDIICanInterfaceRespondent.Init();

    CanMessage rxMsg;
    TickType_t lastTesterActivity = xTaskGetTickCount();

    for (;;) {
        _mcp2515Can.WaitForInterrupt(kCanRxWait);
        const TickType_t now = xTaskGetTickCount();

        while (_mcp2515Can.ReadMessage(rxMsg)) {
            if (rxMsg.isRtr || (rxMsg.id != 0x7DF && rxMsg.id != 0x7E0)) {
                continue;
            }

            lastTesterActivity = now; // любой диагностический запрос = тестер жив

            if (!_oBDIICanInterfaceRespondent.IsConnected()) {
              _oBDIICanInterfaceRespondent.SetConnected(true);
              _lcdExplorer.SetConnectionFlag(CONN_CAN, true);
            }

            uint8_t pciType = (rxMsg.data[0] >> 4) & 0x0F;
            uint8_t* resp =
                _oBDIICanInterfaceRespondent.RecognizeRequestAndGetResponse(rxMsg.data, sizeof(rxMsg.data));
            if (resp && resp[0] != 0x00) {
                _mcp2515Can.SendMessage(resp, 8); // отправит с ID 0x7E8
                // Если это был ответ на Flow Control (0x30) и остались ещё кадры Consecutive Frame (при > 5 DTC)
                if (pciType == 0x03) {
                    while (_oBDIICanInterfaceRespondent.HasPendingMultiFrame()) {
                        osDelay(1);
                        uint8_t* nextCf = _oBDIICanInterfaceRespondent.GetNextConsecutiveFrame();
                        if (nextCf && nextCf[0] != 0x00) {
                            _mcp2515Can.SendMessage(nextCf, 8);
                        }
                    }
                }
            }
        }

        // Сообщений больше нет — проверяем, не молчит ли тестер слишком долго
        if (_oBDIICanInterfaceRespondent.IsConnected() &&
        (xTaskGetTickCount() - lastTesterActivity) >= kTesterTimeout) {
          _oBDIICanInterfaceRespondent.SetConnected(false);
          _lcdExplorer.SetConnectionFlag(CONN_CAN, false);
        }
    }
}

void KLineTask(void const * argument) {
  _kLineInterfaceRespondent.Init();
  for(;;) {
    _kLineInterfaceRespondent.Step();
    _lcdExplorer.SetConnectionFlag(CONN_KLINE, _kLineInterfaceRespondent.IsConnected());
    osDelay(5);
  }
}

void BluetoothTask(void const * argument) {
  _elm327BleRespondent.Init();
  for(;;) {
    _elm327BleRespondent.Step();
    _lcdExplorer.SetConnectionFlag(CONN_BLE, _elm327BleRespondent.IsConnected());
    _obdProtocolArbiter.UpdateDynamicValues(HAL_GetTick());
    osDelay(5);
  }
}
 /* USER CODE END 6 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM1 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM1) {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

extern KLineInterfaceRespondent _kLineInterfaceRespondent;

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
  if (huart->Instance == USART1) {
   _elm327BleRespondent.OnUartRxCompleteFromIsr();
   }
   if (huart->Instance == USART2) {
       _kLineInterfaceRespondent.OnUartRxCompleteFromIsr();
   }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
  if (huart->Instance == USART1) {
   _elm327BleRespondent.OnUartErrorFromIsr();
  }
  if (huart->Instance == USART2) {
   _kLineInterfaceRespondent.OnUartErrorFromIsr();
  }
}

/* USER CODE BEGIN DMA IRQ */
/**
  * @brief This function handles DMA2 stream3 global interrupt.
  */
extern "C" {
  void DMA2_Stream3_IRQHandler(void) {
    /* USER CODE BEGIN DMA2_Stream3_IRQn 0 */

    /* USER CODE END DMA2_Stream3_IRQn 0 */
    HAL_DMA_IRQHandler(&hdma_spi1_tx);
    /* USER CODE BEGIN DMA2_Stream3_IRQn 1 */
    
    /* USER CODE END DMA2_Stream3_IRQn 1 */
  }
}
/* USER CODE END DMA IRQ */

extern "C" void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == GPIO_PIN_13) {
        _mcp2515Can.NotifyFromISR();
    } else if (GPIO_Pin == GPIO_PIN_6) { // Пин PA6, запараллеленный с PA3 (USART2_RX)
        bool isHigh = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_6) == GPIO_PIN_SET);
        _kLineInterfaceRespondent.OnRxPinEdgeFromIsr(isHigh);
    }
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void) {
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1) {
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
void assert_failed(uint8_t *file, uint32_t line) {
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
