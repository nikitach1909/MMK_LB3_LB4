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
#include "fatfs.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <string.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct
{
  uint32_t firstFatLba;
  uint32_t rootLba;
  uint32_t directoryOffset;
  uint32_t cluster;
  uint32_t fatEntryLba;
  uint32_t fatEntryOffset;
  uint32_t fatEntry;
  uint32_t fileLba;
  uint32_t fileSize;
} RootFileInfo;

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#ifndef HSEM_ID_0
#define HSEM_ID_0 (0U) /* HW semaphore 0*/
#endif

#define BMP_WIDTH 100U
#define BMP_HEIGHT 100U
#define BMP_HEADER_SIZE 54U
#define BMP_ROW_SIZE (BMP_WIDTH * 3U)
#define BMP_FILE_SIZE (BMP_HEADER_SIZE + BMP_ROW_SIZE * BMP_HEIGHT)
#define BMP_BLOCK_SIZE 512U
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

SD_HandleTypeDef hsd1;

/* USER CODE BEGIN PV */
uint8_t filetext[12] = "I Love STM32";
UINT testbyte;
FRESULT result;
volatile uint8_t runTask52;
volatile HAL_StatusTypeDef testFileStatus = HAL_BUSY;
RootFileInfo testFile;
volatile uint8_t runTask53;
char readText[64];
UINT readBytes;
volatile uint8_t runTask55;
uint8_t bmpImage[BMP_FILE_SIZE];
UINT bmpBytesRead;
UINT bmpBytesWritten;
UINT bmpBytesVerified;

uint8_t dst[512];
volatile uint32_t sectorLba = 0;
volatile HAL_StatusTypeDef readStatus = HAL_BUSY;
volatile uint8_t writeSector = 0;
volatile HAL_StatusTypeDef writeStatus = HAL_BUSY;
volatile HAL_StatusTypeDef verifyStatus = HAL_BUSY;
volatile HAL_StatusTypeDef task39Status = HAL_BUSY;
RootFileInfo secondFile;
uint8_t rootSector[512];
uint8_t fatSector[512];
uint8_t fileSector[512];

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_SDMMC1_SD_Init(void);
/* USER CODE BEGIN PFP */
//Меня зовут Виталя и реальный кекс!!
//И я любую чику разведу на кекс!!
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static uint16_t ReadLe16(const uint8_t *bytes)
{
  return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8));
}

static uint32_t ReadLe32(const uint8_t *bytes)
{
  return (uint32_t)ReadLe16(bytes) | ((uint32_t)ReadLe16(bytes + 2) << 16);
}

static HAL_StatusTypeDef ReadRootFile(const uint8_t *bootSector, const char *name,
                                      RootFileInfo *file)
{
  uint32_t sectorsPerCluster = bootSector[13];
  uint32_t reservedSectors = ReadLe16(bootSector + 14);
  uint32_t fatCount = bootSector[16];
  uint32_t totalSectors = ReadLe32(bootSector + 32);
  uint32_t fatSize = ReadLe32(bootSector + 36);
  uint32_t rootCluster = ReadLe32(bootSector + 44) & 0x0FFFFFFFU;

  if (ReadLe16(bootSector + 510) != 0xAA55U ||
      ReadLe16(bootSector + 11) != sizeof(dst) ||
      ReadLe16(bootSector + 17) != 0U || ReadLe16(bootSector + 22) != 0U ||
      sectorsPerCluster == 0U || fatCount == 0U || fatSize == 0U ||
      reservedSectors == 0U || reservedSectors >= totalSectors ||
      totalSectors > hsd1.SdCard.LogBlockNbr ||
      fatSize > (totalSectors - reservedSectors) / fatCount)
  {
    return HAL_ERROR;
  }

  uint32_t firstDataLba = reservedSectors + fatCount * fatSize;
  uint32_t clusterCount = (totalSectors - firstDataLba) / sectorsPerCluster;
  if (rootCluster < 2U || rootCluster - 2U >= clusterCount)
  {
    return HAL_ERROR;
  }

  file->firstFatLba = reservedSectors;
  file->rootLba = firstDataLba + (rootCluster - 2U) * sectorsPerCluster;
  HAL_StatusTypeDef status = HAL_SD_ReadBlocks(&hsd1, rootSector, file->rootLba, 1, 1000);
  if (status != HAL_OK)
  {
    return status;
  }

  for (uint32_t offset = 0; offset < sizeof(rootSector); offset += 32U)
  {
    const uint8_t *entry = &rootSector[offset];
    if (entry[0] == 0U)
    {
      break;
    }
    if ((entry[11] & 0x18U) == 0U && memcmp(entry, name, 11U) == 0)
    {
      file->directoryOffset = offset;
      file->cluster = ((uint32_t)(ReadLe16(entry + 20) & 0x0FFFU) << 16) |
                      ReadLe16(entry + 26);
      file->fileSize = ReadLe32(entry + 28);
      break;
    }
  }

  if (file->fileSize == 0U || file->cluster < 2U || file->cluster - 2U >= clusterCount)
  {
    return HAL_ERROR;
  }

  uint32_t fatOffset = file->cluster * 4U;
  if (fatOffset / sizeof(fatSector) >= fatSize)
  {
    return HAL_ERROR;
  }
  file->fatEntryLba = file->firstFatLba + fatOffset / sizeof(fatSector);
  file->fatEntryOffset = fatOffset % sizeof(fatSector);
  status = HAL_SD_ReadBlocks(&hsd1, fatSector, file->firstFatLba, 1, 1000);
  if (status != HAL_OK)
  {
    return status;
  }

  const uint8_t *entrySector = fatSector;
  if (file->fatEntryLba != file->firstFatLba)
  {
    status = HAL_SD_ReadBlocks(&hsd1, fileSector, file->fatEntryLba, 1, 1000);
    if (status != HAL_OK)
    {
      return status;
    }
    entrySector = fileSector;
  }
  file->fatEntry = ReadLe32(entrySector + file->fatEntryOffset) & 0x0FFFFFFFU;
  file->fileLba = firstDataLba + (file->cluster - 2U) * sectorsPerCluster;
  return HAL_SD_ReadBlocks(&hsd1, fileSector, file->fileLba, 1, 1000);
}

static FRESULT WriteTestFile(void)
{
  FRESULT status = f_mount(&SDFatFS, SDPath, 1);
  if (status != FR_OK)
  {
    return status;
  }

  status = f_open(&SDFile, "/testfile.txt", FA_WRITE | FA_CREATE_ALWAYS);
  if (status != FR_OK)
  {
    return status;
  }

  status = f_write(&SDFile, filetext, sizeof(filetext), &testbyte);
  FRESULT closeStatus = f_close(&SDFile);
  if (status != FR_OK)
  {
    return status;
  }
  if (closeStatus == FR_OK && testbyte != sizeof(filetext))
  {
    return FR_DENIED;
  }
  return closeStatus;
}

static FRESULT ReadTestText(void)
{
  FRESULT status = f_mount(&SDFatFS, SDPath, 1);
  if (status != FR_OK)
  {
    return status;
  }

  status = f_open(&SDFile, "/FATFST~1.TXT", FA_READ);
  if (status != FR_OK)
  {
    return status;
  }

  status = f_read(&SDFile, readText, sizeof(readText) - 1U, &readBytes);
  readText[readBytes] = '\0';
  FRESULT closeStatus = f_close(&SDFile);
  return status == FR_OK ? closeStatus : status;
}

static FRESULT ReadBmp(uint8_t verify)
{
  FRESULT status = f_open(&SDFile, "/red.bmp", FA_READ);
  if (status != FR_OK)
  {
    return status;
  }

  UINT *total = verify ? &bmpBytesVerified : &bmpBytesRead;
  *total = 0;
  if (f_size(&SDFile) != sizeof(bmpImage))
  {
    status = FR_INVALID_PARAMETER;
  }

  for (UINT offset = 0; status == FR_OK && offset < sizeof(bmpImage); offset += BMP_BLOCK_SIZE)
  {
    UINT count = sizeof(bmpImage) - offset;
    if (count > BMP_BLOCK_SIZE)
    {
      count = BMP_BLOCK_SIZE;
    }
    uint8_t *buffer = verify ? fileSector : &bmpImage[offset];
    UINT bytesRead = 0;
    status = f_read(&SDFile, buffer, count, &bytesRead);
    *total += bytesRead;
    if (status == FR_OK &&
        (bytesRead != count || (verify && memcmp(buffer, &bmpImage[offset], count) != 0)))
    {
      status = FR_DISK_ERR;
    }
  }

  FRESULT closeStatus = f_close(&SDFile);
  return status == FR_OK ? closeStatus : status;
}

static FRESULT WriteBmp(void)
{
  FRESULT status = f_open(&SDFile, "/red.bmp", FA_WRITE | FA_OPEN_EXISTING);
  if (status != FR_OK)
  {
    return status;
  }

  bmpBytesWritten = 0;
  for (UINT offset = 0; status == FR_OK && offset < sizeof(bmpImage); offset += BMP_BLOCK_SIZE)
  {
    UINT count = sizeof(bmpImage) - offset;
    if (count > BMP_BLOCK_SIZE)
    {
      count = BMP_BLOCK_SIZE;
    }
    UINT bytesWritten = 0;
    status = f_write(&SDFile, &bmpImage[offset], count, &bytesWritten);
    bmpBytesWritten += bytesWritten;
    if (status == FR_OK && bytesWritten != count)
    {
      status = FR_DISK_ERR;
    }
  }

  FRESULT closeStatus = f_close(&SDFile);
  return status == FR_OK ? closeStatus : status;
}

static FRESULT DrawBmpSquare(void)
{
  FRESULT status = f_mount(&SDFatFS, SDPath, 1);
  if (status != FR_OK)
  {
    return status;
  }
  status = ReadBmp(0);
  if (status != FR_OK)
  {
    return status;
  }

  if (ReadLe16(bmpImage) != 0x4D42U || ReadLe32(bmpImage + 2) != sizeof(bmpImage) ||
      ReadLe32(bmpImage + 10) != BMP_HEADER_SIZE || ReadLe32(bmpImage + 14) != 40U ||
      ReadLe32(bmpImage + 18) != BMP_WIDTH || ReadLe32(bmpImage + 22) != BMP_HEIGHT ||
      ReadLe16(bmpImage + 26) != 1U || ReadLe16(bmpImage + 28) != 24U ||
      ReadLe32(bmpImage + 30) != 0U)
  {
    return FR_INVALID_PARAMETER;
  }

  for (UINT y = 30; y < 70U; y++)
  {
    UINT row = BMP_HEADER_SIZE + (BMP_HEIGHT - 1U - y) * BMP_ROW_SIZE;
    for (UINT x = 30; x < 70U; x++)
    {
      UINT pixel = row + x * 3U;
      bmpImage[pixel] = 238U;      /* Blue */
      bmpImage[pixel + 1U] = 130U; /* Green */
      bmpImage[pixel + 2U] = 238U; /* Red */
    }
  }

  status = WriteBmp();
  return status == FR_OK ? ReadBmp(1) : status;
}

static void WriteAndVerifySector(uint32_t lba)
{
  static uint8_t readBack[512];

  writeStatus = HAL_SD_WriteBlocks(&hsd1, dst, lba, 1, 1000);
  if (writeStatus != HAL_OK)
  {
    return;
  }

  uint32_t start = HAL_GetTick();
  while (HAL_SD_GetCardState(&hsd1) != HAL_SD_CARD_TRANSFER)
  {
    if (HAL_GetTick() - start >= 1000U)
    {
      writeStatus = HAL_TIMEOUT;
      return;
    }
  }

  verifyStatus = HAL_SD_ReadBlocks(&hsd1, readBack, lba, 1, 1000);
  if (verifyStatus == HAL_OK && memcmp(dst, readBack, sizeof(dst)) != 0)
  {
    verifyStatus = HAL_ERROR;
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
/* USER CODE BEGIN Boot_Mode_Sequence_0 */
  int32_t timeout;
/* USER CODE END Boot_Mode_Sequence_0 */

/* USER CODE BEGIN Boot_Mode_Sequence_1 */
  /* Wait until CPU2 boots and enters in stop mode or timeout*/
  timeout = 0xFFFF;
  while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) != RESET) && (timeout-- > 0));
  if ( timeout < 0 )
  {
  Error_Handler();
  }
/* USER CODE END Boot_Mode_Sequence_1 */
  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();
/* USER CODE BEGIN Boot_Mode_Sequence_2 */
/* When system initialization is finished, Cortex-M7 will release Cortex-M4 by means of
HSEM notification */
/*HW semaphore Clock enable*/
__HAL_RCC_HSEM_CLK_ENABLE();
/*Take HSEM */
HAL_HSEM_FastTake(HSEM_ID_0);
/*Release HSEM in order to notify the CPU2(CM4)*/
HAL_HSEM_Release(HSEM_ID_0,0);
/* wait until CPU2 wakes up from stop mode */
timeout = 0xFFFF;
while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) == RESET) && (timeout-- > 0));
if ( timeout < 0 )
{
Error_Handler();
}
/* USER CODE END Boot_Mode_Sequence_2 */

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_SDMMC1_SD_Init();
  MX_FATFS_Init();
  /* USER CODE BEGIN 2 */
  readStatus = HAL_SD_ReadBlocks(&hsd1, dst, sectorLba, 1, 1000);

  if (readStatus == HAL_OK && sectorLba == 0U)
  {
    if (runTask52)
    {
      result = WriteTestFile();
      if (result == FR_OK)
      {
        testFileStatus = ReadRootFile(dst, "TESTFILETXT", &testFile);
      }
    }
    else if (runTask53)
    {
      result = ReadTestText();
    }
    else if (runTask55)
    {
      result = DrawBmpSquare();
    }
    else
    {
      task39Status = ReadRootFile(dst, "SECOND  TXT", &secondFile);
    }
  }

  /* Enable the write in the debugger after checking the sector. */
  if (writeSector && readStatus == HAL_OK)
  {
    if (sectorLba == 32800U && memcmp(dst, "0123456789", 10U) == 0)
    {
      /* Task 41: replace the first ten bytes of elec.txt. */
      memcpy(dst, "ABCDEFGHIJ", 10U);
      WriteAndVerifySector(sectorLba);
    }
    else if (sectorLba == 32768U && memcmp(&dst[192], "ELEC    TXT", 11U) == 0)
    {
      WriteAndVerifySector(sectorLba);
    }
  }

  /* USER CODE END 2 */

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

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_DIRECT_SMPS_SUPPLY);
  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}
  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 5;
  RCC_OscInitStruct.PLL.PLLN = 160;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 8;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief SDMMC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SDMMC1_SD_Init(void)
{

  /* USER CODE BEGIN SDMMC1_Init 0 */

  /* USER CODE END SDMMC1_Init 0 */

  /* USER CODE BEGIN SDMMC1_Init 1 */

  /* USER CODE END SDMMC1_Init 1 */
  hsd1.Instance = SDMMC1;
  hsd1.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
  hsd1.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
  hsd1.Init.BusWide = SDMMC_BUS_WIDE_4B;
  hsd1.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_ENABLE;
  hsd1.Init.ClockDiv = 2;
  if (HAL_SD_Init(&hsd1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SDMMC1_Init 2 */

  /* USER CODE END SDMMC1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();

}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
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
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

