

/* The ESP32 has four SPi buses, however as of right now only two of
 * them are available to use, HSPI and VSPI. Simply using the SPI API
 * as illustrated in Arduino examples will use VSPI, leaving HSPI unused.
 *
 * However if we simply initialize two instance of the SPI class for both
 * of these buses both can be used. However when just using these the Arduino
 * way only will actually be outputting at a time.
 *
 * Logic analyzer capture is in the same folder as this example as
 * "multiple_bus_output.png"
 *
 * created 30/04/2018 by Alistair Symonds
 */
#include <SPI.h>

// Define ALTERNATE_PINS to use non-standard GPIO pins for SPI bus

#ifdef ALTERNATE_PINS
#define VSPI_MISO 2
#define VSPI_MOSI 4
#define VSPI_SCLK 0
#define VSPI_SS 33
#else
#define VSPI_MISO MISO
#define VSPI_MOSI MOSI
#define VSPI_SCLK SCK
#define VSPI_SS SS
#endif

#if !defined(CONFIG_IDF_TARGET_ESP32)
#define VSPI FSPI
#endif

#define SFE_ENS160_PART_ID 0x00
#define ENS16X_REGISTER_ADDRESS_OPMODE (0x10)  // This 1-byte register sets the Operating Mode of the ENS16x. The Host System can write a new OPMODE at any time.
#define SFE_ENS160_DATA_TVOC 0x22
#define SFE_ENS160_DATA_ECO2 0x24
#define ENS160_DEVICE_ID 0x0160
#define SPI_READ 0x01

//// Operating Mode
#define ENS16X_OPERATING_MODE_DEEP_SLEEP ((uint8_t)0x00)  // low-power standby (DEEP_SLEEP)
#define ENS16X_OPERATING_MODE_IDLE ((uint8_t)0x01)        // low-power
#define ENS16X_OPERATING_MODE_STANDARD ((uint8_t)0x02)    // Gas Sensing Mode
#define ENS16X_OPERATING_MODE_RESET ((uint8_t)0xF0)       // Device reset to the power-on configuration.
#define ENS16X_OPERATING_MODE_UNKNOWN ((uint8_t)0xFF)     // Internal

static const int spiClk = 1000000;  // 1 MHz

//uninitialized pointers to SPI objects
SPIClass *vspi = NULL;
static uint16_t operatingMode;

void setup() {
  Serial.begin(115200);

  Serial.println("begin..");

  //initialize two instances of the SPIClass attached to VSPI and HSPI respectively
  vspi = new SPIClass(VSPI);

  //clock miso mosi ss

#ifndef ALTERNATE_PINS
  //initialize vspi with default pins
  //SCLK = 18, MISO = 19, MOSI = 23, SS = 5
  vspi->begin();
#else
  //alternatively route through GPIO pins of your choice
  vspi->begin(VSPI_SCLK, VSPI_MISO, VSPI_MOSI, VSPI_SS);  //SCLK, MISO, MOSI, SS
#endif

  //set up slave select pins as outputs as the Arduino API
  //doesn't handle automatically pulling SS low
  pinMode(vspi->pinSS(), OUTPUT);  //VSPI SS

  while (initialize() != true) {
    Serial.print(".");
    delay(1000);
  }

  startStandardMeasure();

  Serial.println("success");
}

// the loop function runs over and over again until power down or reset
void loop() {
  //use the SPI buses
  spiCommand(vspi, 0b01010101);  // junk data to illustrate usage

  Serial.print("Total Volatile Organic Compounds: ");
  Serial.print(getTVOC());
  Serial.println("ppb");

  Serial.print("CO2 concentration: ");
  Serial.print(getECO2());
  Serial.println("ppm");

  Serial.println();

  delay(1000);
}

void spiCommand(SPIClass *spi, byte data) {
  //use it as you would the regular arduino SPI API
  spi->beginTransaction(SPISettings(spiClk, MSBFIRST, SPI_MODE0));
  digitalWrite(spi->pinSS(), LOW);  //pull SS slow to prep other end for transfer
  spi->transfer(data);
  digitalWrite(spi->pinSS(), HIGH);  //pull ss high to signify end of data transfer
  spi->endTransaction();
}

int readRegisterRegion(uint8_t reg, uint8_t *data, uint16_t numBytes) {
  if (!vspi)
    return -1;

  int i;  // counter in loop
          // Apply settings
  vspi->beginTransaction(SPISettings(spiClk, MSBFIRST, SPI_MODE0));
  // Signal communication start
  digitalWrite(SS, LOW);

  // ENS160 expects bits [7:1] to be the address and the leading
  // bit to be a "one" for a read.
  reg = ((reg << 1) | SPI_READ);
  vspi->transfer(reg);

  for (i = 0; i < numBytes; i++) {
    *data++ = vspi->transfer(0x00);
  }

  // End transaction
  digitalWrite(SS, HIGH);
  vspi->endTransaction();
  return 0;
}

int writeRegisterRegion(uint16_t address, uint8_t *data, const size_t size) {
  vspi->beginTransaction(SPISettings(spiClk, MSBFIRST, SPI_MODE0));

  digitalWrite(SS, LOW);
  {
    for (size_t i = 0; i < size; i++) {
      vspi->transfer(((uint8_t)address + i) << 1);
      vspi->transfer(data[i]);
    }
  }
  digitalWrite(SS, HIGH);

  vspi->endTransaction();

  return 0;  // RESULT_OK;
}

int setOperatingMode(uint8_t mode) {
  int result = 0;
  // Before switching to a measurement mode, the idle mode must be activated.
  if ((mode != ENS16X_OPERATING_MODE_IDLE)
      && (mode != ENS16X_OPERATING_MODE_RESET)
      && (operatingMode != ENS16X_OPERATING_MODE_IDLE)) {
    result = setOperatingMode(ENS16X_OPERATING_MODE_IDLE);
    if (result != 0) {
      return result;
    }
  }

  result = writeRegisterRegion(ENS16X_REGISTER_ADDRESS_OPMODE, &mode, sizeof(mode));
  if (result == 0) {
    operatingMode = mode;
  }

  return result;
}

int startStandardMeasure() {
  return setOperatingMode(ENS16X_OPERATING_MODE_STANDARD);
}

uint16_t getUniqueID() {
  int32_t retVal;
  uint8_t tempVal[2] = { 0 };
  uint16_t id;

  retVal = readRegisterRegion(SFE_ENS160_PART_ID, tempVal, 2);

  id = tempVal[0];
  id |= tempVal[1] << 8;

  if (retVal != 0)
    return 0;

  return id;
}

bool initialize(void) {
  uint16_t uniqueID;

  uniqueID = getUniqueID();

  if (uniqueID != ENS160_DEVICE_ID)
    return false;

  return true;
}

uint16_t getTVOC() {
  int32_t retVal;
  uint16_t tvoc;
  uint8_t tempVal[2] = { 0 };

  retVal = readRegisterRegion(SFE_ENS160_DATA_TVOC, tempVal, 2);

  if (retVal != 0)
    return 0;

  tvoc = tempVal[0];
  tvoc |= tempVal[1] << 8;

  return tvoc;
}

uint16_t getECO2() {
  int32_t retVal;
  uint16_t eco;
  uint8_t tempVal[2] = { 0 };

  retVal = readRegisterRegion(SFE_ENS160_DATA_ECO2, tempVal, 2);

  if (retVal != 0)
    return 0;

  eco = tempVal[0];
  eco |= tempVal[1] << 8;

  return eco;
}