#ifndef BNO055_H
#define BNO055_H

#include "main.h"

/*
 * 7-bit I2C address of the BNO055.
 * 0x28 with the ADR pin unconnected (Adafruit default),
 * 0x29 with ADR connected to 3.3V.
 */
#define BNO055_I2C_ADDR       0x28

/* BNO055 registers (page 0) */
#define BNO055_REG_CHIP_ID     0x00
#define BNO055_REG_ACC_ID      0x01
#define BNO055_REG_MAG_ID      0x02
#define BNO055_REG_GYR_ID      0x03
#define BNO055_REG_SW_REV_LSB  0x04
#define BNO055_REG_PAGE_ID     0x07
#define BNO055_REG_ACC_DATA    0x08
#define BNO055_REG_EULER_H     0x1A
#define BNO055_REG_CALIB_STAT  0x35
#define BNO055_REG_ST_RESULT   0x36
#define BNO055_REG_SYS_STATUS  0x39
#define BNO055_REG_SYS_ERR     0x3A
#define BNO055_REG_UNIT_SEL    0x3B
#define BNO055_REG_OPR_MODE    0x3D
#define BNO055_REG_PWR_MODE    0x3E
#define BNO055_REG_SYS_TRIGGER 0x3F

/* Value of the CHIP_ID register */
#define BNO055_CHIP_ID         0xA0

/* Operating modes */
#define BNO055_MODE_CONFIG     0x00
#define BNO055_MODE_NDOF       0x0C

/* Orientation in degrees */
typedef struct
{
    float heading;  /* 0 to 360, compass direction */
    float roll;     /* -90 to 90 */
    float pitch;    /* -180 to 180 */
} BNO055_Euler;

/*
 * Calibration level of each sensor, 0 (not calibrated)
 * to 3 (fully calibrated).
 */
typedef struct
{
    uint8_t system;
    uint8_t gyro;
    uint8_t accel;
    uint8_t mag;
} BNO055_Calibration;

/* A 3-axis reading */
typedef struct
{
    float x;
    float y;
    float z;
} BNO055_Vector;

/* Every sensor reading the BNO055 produces */
typedef struct
{
    BNO055_Vector accel;        /* acceleration incl. gravity, m/s^2 */
    BNO055_Vector mag;          /* magnetic field, microtesla */
    BNO055_Vector gyro;         /* rotation rate, degrees/s */
    BNO055_Euler  euler;        /* orientation, degrees */
    float         quat_w;       /* orientation as a unit quaternion */
    float         quat_x;
    float         quat_y;
    float         quat_z;
    BNO055_Vector linearAccel;  /* acceleration without gravity, m/s^2 */
    BNO055_Vector gravity;      /* gravity direction, m/s^2 */
    int8_t        temperature;  /* degrees Celsius */
    BNO055_Calibration calib;
} BNO055_Data;

/* Chip IDs, self-test and status, for checking the sensor is healthy */
typedef struct
{
    uint8_t  chipId;        /* should be 0xA0 */
    uint8_t  accelId;       /* should be 0xFB */
    uint8_t  magId;         /* should be 0x32 */
    uint8_t  gyroId;        /* should be 0x0F */
    uint16_t swRevision;
    uint8_t  selfTest;      /* bits: 0 = accel, 1 = mag, 2 = gyro, 3 = MCU; 1 = pass */
    uint8_t  sysStatus;     /* 5 = sensor fusion running */
    uint8_t  sysError;      /* 0 = no error */
} BNO055_Info;

/*
 * Reset the BNO055 and start sensor fusion (NDOF mode).
 * Takes about 1 second. Returns HAL_OK if the sensor was found.
 */
HAL_StatusTypeDef BNO055_Init(void);

/* Read the current orientation */
HAL_StatusTypeDef BNO055_GetEuler(BNO055_Euler *euler);

/* Read how well each sensor is calibrated */
HAL_StatusTypeDef BNO055_GetCalibration(BNO055_Calibration *calib);

/* Read every sensor value in one go */
HAL_StatusTypeDef BNO055_GetAll(BNO055_Data *data);

/* Read chip IDs, self-test result and system status */
HAL_StatusTypeDef BNO055_GetInfo(BNO055_Info *info);

#endif
