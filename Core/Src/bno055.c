#include "bno055.h"

extern I2C_HandleTypeDef hi2c1;


/* -----------------------------------------------------------
 * Low-level helper functions
 * -----------------------------------------------------------
 */

static HAL_StatusTypeDef BNO055_Write(uint8_t reg, uint8_t value)
{
    return HAL_I2C_Mem_Write(
        &hi2c1,
        BNO055_I2C_ADDR << 1,
        reg,
        I2C_MEMADD_SIZE_8BIT,
        &value,
        1,
        100
    );
}


static HAL_StatusTypeDef BNO055_Read(uint8_t reg, uint8_t *data, uint16_t length)
{
    return HAL_I2C_Mem_Read(
        &hi2c1,
        BNO055_I2C_ADDR << 1,
        reg,
        I2C_MEMADD_SIZE_8BIT,
        data,
        length,
        100
    );
}


/* Wait up to timeout_ms for the chip ID to read back correctly */
static HAL_StatusTypeDef BNO055_WaitForChipId(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    uint8_t  id    = 0;

    while (HAL_GetTick() - start < timeout_ms)
    {
        if (BNO055_Read(BNO055_REG_CHIP_ID, &id, 1) == HAL_OK &&
            id == BNO055_CHIP_ID)
        {
            return HAL_OK;
        }

        HAL_Delay(10);
    }

    return HAL_ERROR;
}


/* -----------------------------------------------------------
 * Initialize the BNO055
 * -----------------------------------------------------------
 */

HAL_StatusTypeDef BNO055_Init(void)
{
    /*
     * The BNO055 takes about 650 ms to boot after power-up.
     */
    if (BNO055_WaitForChipId(1000) != HAL_OK)
    {
        return HAL_ERROR;
    }


    /*
     * Settings can only be changed in CONFIG mode.
     */
    BNO055_Write(BNO055_REG_OPR_MODE, BNO055_MODE_CONFIG);
    HAL_Delay(25);


    /*
     * Reset so we always start from a known state.
     */
    BNO055_Write(BNO055_REG_SYS_TRIGGER, 0x20);
    HAL_Delay(50);

    if (BNO055_WaitForChipId(1000) != HAL_OK)
    {
        return HAL_ERROR;
    }

    HAL_Delay(50);


    /*
     * Normal power mode, register page 0.
     */
    BNO055_Write(BNO055_REG_PWR_MODE, 0x00);
    HAL_Delay(10);

    BNO055_Write(BNO055_REG_PAGE_ID, 0x00);


    /*
     * Units: m/s^2, degrees/s, degrees, Celsius.
     */
    BNO055_Write(BNO055_REG_UNIT_SEL, 0x00);


    /*
     * Use the external 32.768 kHz crystal on the Adafruit
     * board for better accuracy.
     */
    BNO055_Write(BNO055_REG_SYS_TRIGGER, 0x80);
    HAL_Delay(10);


    /*
     * NDOF = sensor fusion using the accelerometer, gyroscope
     * and magnetometer to give absolute orientation.
     */
    if (BNO055_Write(BNO055_REG_OPR_MODE, BNO055_MODE_NDOF) != HAL_OK)
    {
        return HAL_ERROR;
    }

    HAL_Delay(20);

    return HAL_OK;
}


/* -----------------------------------------------------------
 * Read orientation
 * -----------------------------------------------------------
 */

HAL_StatusTypeDef BNO055_GetEuler(BNO055_Euler *euler)
{
    /*
     * 6 bytes starting at EULER_H_LSB:
     * heading, roll, pitch as little-endian 16-bit values.
     * 16 counts = 1 degree.
     */
    uint8_t data[6];

    HAL_StatusTypeDef status = BNO055_Read(BNO055_REG_EULER_H, data, sizeof(data));

    if (status != HAL_OK)
    {
        return status;
    }

    int16_t heading = (int16_t)((data[1] << 8) | data[0]);
    int16_t roll    = (int16_t)((data[3] << 8) | data[2]);
    int16_t pitch   = (int16_t)((data[5] << 8) | data[4]);

    euler->heading = heading / 16.0f;
    euler->roll    = roll    / 16.0f;
    euler->pitch   = pitch   / 16.0f;

    return HAL_OK;
}


/* -----------------------------------------------------------
 * Read calibration status
 * -----------------------------------------------------------
 */

HAL_StatusTypeDef BNO055_GetCalibration(BNO055_Calibration *calib)
{
    /*
     * CALIB_STAT bits:
     * 7-6 = system, 5-4 = gyro, 3-2 = accel, 1-0 = mag
     */
    uint8_t stat;

    HAL_StatusTypeDef status = BNO055_Read(BNO055_REG_CALIB_STAT, &stat, 1);

    if (status != HAL_OK)
    {
        return status;
    }

    calib->system = (stat >> 6) & 0x03;
    calib->gyro   = (stat >> 4) & 0x03;
    calib->accel  = (stat >> 2) & 0x03;
    calib->mag    =  stat       & 0x03;

    return HAL_OK;
}


/* -----------------------------------------------------------
 * Read every sensor value
 * -----------------------------------------------------------
 */

/* Little-endian signed 16-bit value at data[i] */
static int16_t ToInt16(const uint8_t *data, uint16_t i)
{
    return (int16_t)((data[i + 1] << 8) | data[i]);
}


/* Three 16-bit values at data[i], each divided by scale */
static BNO055_Vector ToVector(const uint8_t *data, uint16_t i, float scale)
{
    BNO055_Vector v;

    v.x = ToInt16(data, i)     / scale;
    v.y = ToInt16(data, i + 2) / scale;
    v.z = ToInt16(data, i + 4) / scale;

    return v;
}


HAL_StatusTypeDef BNO055_GetAll(BNO055_Data *out)
{
    /*
     * Registers 0x08 - 0x35 hold all the sensor data, so read
     * them in a single 46-byte transfer. Offsets below are
     * relative to 0x08.
     *
     *  0  accel        (100 counts = 1 m/s^2)
     *  6  mag          (16 counts = 1 microtesla)
     * 12  gyro         (16 counts = 1 degree/s)
     * 18  euler        (16 counts = 1 degree)
     * 24  quaternion   (16384 counts = 1.0)
     * 32  linear accel (100 counts = 1 m/s^2)
     * 38  gravity      (100 counts = 1 m/s^2)
     * 44  temperature  (1 count = 1 degree C)
     * 45  calibration status
     */
    uint8_t data[46];

    HAL_StatusTypeDef status = BNO055_Read(BNO055_REG_ACC_DATA, data, sizeof(data));

    if (status != HAL_OK)
    {
        return status;
    }

    out->accel = ToVector(data, 0, 100.0f);
    out->mag   = ToVector(data, 6, 16.0f);
    out->gyro  = ToVector(data, 12, 16.0f);

    out->euler.heading = ToInt16(data, 18) / 16.0f;
    out->euler.roll    = ToInt16(data, 20) / 16.0f;
    out->euler.pitch   = ToInt16(data, 22) / 16.0f;

    out->quat_w = ToInt16(data, 24) / 16384.0f;
    out->quat_x = ToInt16(data, 26) / 16384.0f;
    out->quat_y = ToInt16(data, 28) / 16384.0f;
    out->quat_z = ToInt16(data, 30) / 16384.0f;

    out->linearAccel = ToVector(data, 32, 100.0f);
    out->gravity     = ToVector(data, 38, 100.0f);

    out->temperature = (int8_t)data[44];

    out->calib.system = (data[45] >> 6) & 0x03;
    out->calib.gyro   = (data[45] >> 4) & 0x03;
    out->calib.accel  = (data[45] >> 2) & 0x03;
    out->calib.mag    =  data[45]       & 0x03;

    return HAL_OK;
}


/* -----------------------------------------------------------
 * Read chip IDs, self-test result and system status
 * -----------------------------------------------------------
 */

HAL_StatusTypeDef BNO055_GetInfo(BNO055_Info *info)
{
    uint8_t ids[6];
    HAL_StatusTypeDef status;

    /* CHIP_ID, ACC_ID, MAG_ID, GYR_ID, SW_REV_LSB, SW_REV_MSB */
    status = BNO055_Read(BNO055_REG_CHIP_ID, ids, sizeof(ids));

    if (status != HAL_OK)
    {
        return status;
    }

    info->chipId     = ids[0];
    info->accelId    = ids[1];
    info->magId      = ids[2];
    info->gyroId     = ids[3];
    info->swRevision = (uint16_t)((ids[5] << 8) | ids[4]);

    if ((status = BNO055_Read(BNO055_REG_ST_RESULT,  &info->selfTest,  1)) != HAL_OK) { return status; }
    if ((status = BNO055_Read(BNO055_REG_SYS_STATUS, &info->sysStatus, 1)) != HAL_OK) { return status; }
    if ((status = BNO055_Read(BNO055_REG_SYS_ERR,    &info->sysError,  1)) != HAL_OK) { return status; }

    return HAL_OK;
}
