/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "bsp_err_check.h"
#include "esp_spiffs.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"

#include "bsp/m5stack_tab5.h"

static const char          *TAG                = "M5Stack Tab5";
static sd_pwr_ctrl_handle_t pwr_ctrl_handle    = NULL; //SD LDO handle
static sdmmc_card_t        *bsp_sdcard         = NULL; // Global uSD card handler
static bool                 spi_sd_initialized = false;

static const char *bsp_storage_partition_label = CONFIG_BSP_SPIFFS_PARTITION_LABEL;
static const char *bsp_storage_base_path = CONFIG_BSP_SPIFFS_MOUNT_POINT;

esp_err_t bsp_storage_mount( void )
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path       = bsp_storage_base_path,
        .partition_label = bsp_storage_partition_label,
        .max_files       = CONFIG_BSP_SPIFFS_MAX_FILES,
#ifdef CONFIG_BSP_SPIFFS_FORMAT_ON_MOUNT_FAIL
        .format_if_mount_failed = true,
#else
        .format_if_mount_failed = false,
#endif
    };

    esp_err_t ret = esp_vfs_spiffs_register( &conf );

    if ( ret != ESP_OK ) {
        if ( ret == ESP_FAIL ) {
            ESP_LOGE( TAG, "Failed to mount or format filesystem" );
        }
        else if ( ret == ESP_ERR_NOT_FOUND ) {
            ESP_LOGE( TAG, "Failed to find SPIFFS partition" );
        }
        else {
            ESP_LOGE( TAG, "Failed to initialize SPIFFS (%s)", esp_err_to_name( ret ) );
        }
        return ret;
    }


    return ESP_OK;
}

esp_err_t bsp_storage_unmount( void )
{
    return esp_vfs_spiffs_unregister( bsp_storage_partition_label );
}

esp_err_t bsp_storage_info(  size_t *total_size, size_t *used_size )
{
    esp_err_t ret_val;
    size_t total = 0, used = 0;
    ret_val = esp_spiffs_info( bsp_storage_partition_label, &total, &used );
    if ( ret_val != ESP_OK ) {
        ESP_LOGE( TAG, "Failed to get SPIFFS partition information (%s)", esp_err_to_name( ret_val ) );
    }
    else {
        ESP_LOGI( TAG, "Partition size: total: %d, used: %d", total, used );
        *total_size = total;
        *used_size   = used;
    }

    return ret_val;    
}

const char * bsp_storage_path( void )
{
    return bsp_storage_base_path;
}

const char * bsp_storage_label( void )
{
    return bsp_storage_partition_label;
}

sdmmc_card_t *bsp_sdcard_get_handle( void )
{
    return bsp_sdcard;
}

void bsp_sdcard_get_sdmmc_host( const int slot, sdmmc_host_t *config )
{
    assert( config );
    sdmmc_host_t host_config = SDMMC_HOST_DEFAULT();
    host_config.slot         = slot;
    host_config.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    memcpy( config, &host_config, sizeof( sdmmc_host_t ) );
}

void bsp_sdcard_get_sdspi_host( const int slot, sdmmc_host_t *config )
{
    assert( config );
    sdmmc_host_t host_config = SDSPI_HOST_DEFAULT();
    host_config.slot         = slot;

    memcpy( config, &host_config, sizeof( sdmmc_host_t ) );
}

void bsp_sdcard_sdmmc_get_slot( const int slot, sdmmc_slot_config_t *config )
{
    assert( config );
    memset( config, 0, sizeof( sdmmc_slot_config_t ) );
    /* SD card is connected to Slot 0 pins. Slot 0 uses IO MUX, so not specifying the pins here */
    config->cd    = SDMMC_SLOT_NO_CD;
    config->wp    = SDMMC_SLOT_NO_WP;
    config->cmd   = BSP_SD_CMD;
    config->clk   = BSP_SD_CLK;
    config->d0    = BSP_SD_D0;
    config->d1    = BSP_SD_D1;
    config->d2    = BSP_SD_D2;
    config->d3    = BSP_SD_D3;
    config->width = 4;
    config->flags = 0;
}

void bsp_sdcard_sdspi_get_slot( const spi_host_device_t spi_host, sdspi_device_config_t *config )
{
    assert( config );
    memset( config, 0, sizeof( sdspi_device_config_t ) );
    config->gpio_cs  = BSP_SD_SPI_CS;
    config->gpio_cd  = SDSPI_SLOT_NO_CD;
    config->gpio_wp  = SDSPI_SLOT_NO_WP;
    config->gpio_int = GPIO_NUM_NC;
    config->host_id  = spi_host;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL( 5, 2, 0 )
    config->gpio_wp_polarity = SDSPI_IO_ACTIVE_LOW;
#endif
}

esp_err_t bsp_sdcard_power_on( void )
{
    if ( pwr_ctrl_handle == NULL ) {
        const sd_pwr_ctrl_ldo_config_t ldo_cfg = { .ldo_chan_id = 4 /* BSP_SD_LDO_CHANNEL */ };
        esp_err_t                      ret     = sd_pwr_ctrl_new_on_chip_ldo( &ldo_cfg, &pwr_ctrl_handle );
        if ( ret != ESP_OK )
            return ret;
    }
    return ESP_OK;
}

esp_err_t bsp_sdcard_power_off( void )
{
    if ( pwr_ctrl_handle ) {
        (void)sd_pwr_ctrl_del_on_chip_ldo( pwr_ctrl_handle );
        pwr_ctrl_handle = NULL;
    }
    return ESP_OK;
}

esp_err_t bsp_sdcard_sdmmc_mount( bsp_sdcard_cfg_t *cfg )
{
    sdmmc_host_t                           sdhost       = { 0 };
    sdmmc_slot_config_t                    sdslot       = { 0 };
    const esp_vfs_fat_sdmmc_mount_config_t mount_config = {
#ifdef CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL
        .format_if_mount_failed = true,
#else
        .format_if_mount_failed = false,
#endif
        .max_files            = BSP_SD_MAX_FILES,
        .allocation_unit_size = 16 * 1024
    };
    assert( cfg );

    if ( !cfg->mount ) {
        cfg->mount = &mount_config;
    }

    if ( !cfg->host ) {
        bsp_sdcard_get_sdmmc_host( SDMMC_HOST_SLOT_0, &sdhost );
        cfg->host = &sdhost;
    }

    if ( !cfg->slot.sdmmc ) {
        bsp_sdcard_sdmmc_get_slot( SDMMC_HOST_SLOT_0, &sdslot );
        cfg->slot.sdmmc = &sdslot;
    }

    ESP_RETURN_ON_ERROR( bsp_sdcard_power_on(), TAG, "Failed to power on SD card" );
    cfg->host->pwr_ctrl_handle = pwr_ctrl_handle;

#if !defined( CONFIG_FATFS_LONG_FILENAMES ) || defined( CONFIG_FATFS_LFN_NONE )
    ESP_LOGW( TAG, "Warning: Long filenames on SD card are disabled in menuconfig!" );
#endif

    return esp_vfs_fat_sdmmc_mount( BSP_SD_MOUNT_POINT, cfg->host, cfg->slot.sdmmc, cfg->mount, &bsp_sdcard );
}

esp_err_t bsp_sdcard_sdspi_mount( bsp_sdcard_cfg_t *cfg )
{
    sdmmc_host_t                           sdhost       = { 0 };
    sdspi_device_config_t                  sdslot       = { 0 };
    const esp_vfs_fat_sdmmc_mount_config_t mount_config = {
#ifdef CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL
        .format_if_mount_failed = true,
#else
        .format_if_mount_failed = false,
#endif
        .max_files            = BSP_SD_MAX_FILES,
        .allocation_unit_size = 16 * 1024
    };
    assert( cfg );
    ESP_LOGD( TAG, "Initialize SPI bus" );
    const spi_bus_config_t buscfg = {
        .sclk_io_num     = BSP_SD_SPI_CLK,
        .mosi_io_num     = BSP_SD_SPI_MOSI,
        .miso_io_num     = BSP_SD_SPI_MISO,
        .quadwp_io_num   = GPIO_NUM_NC,
        .quadhd_io_num   = GPIO_NUM_NC,
        .max_transfer_sz = 4000,
    };
    ESP_RETURN_ON_ERROR( spi_bus_initialize( BSP_SDSPI_HOST, &buscfg, SPI_DMA_CH_AUTO ), TAG, "SPI init failed" );
    spi_sd_initialized = true;

    if ( !cfg->mount ) {
        cfg->mount = &mount_config;
    }

    if ( !cfg->host ) {
        bsp_sdcard_get_sdspi_host( SDMMC_HOST_SLOT_0, &sdhost );
        cfg->host = &sdhost;
    }

    if ( !cfg->slot.sdspi ) {
        bsp_sdcard_sdspi_get_slot( BSP_SDSPI_HOST, &sdslot );
        cfg->slot.sdspi = &sdslot;
    }

    ESP_RETURN_ON_ERROR( bsp_sdcard_power_on(), TAG, "Failed to power on SD card" );

    cfg->host->pwr_ctrl_handle = pwr_ctrl_handle;

#if !CONFIG_FATFS_LONG_FILENAMES
    ESP_LOGW( TAG, "Warning: Long filenames on SD card are disabled in menuconfig!" );
#endif

    return esp_vfs_fat_sdspi_mount( BSP_SD_MOUNT_POINT, cfg->host, cfg->slot.sdspi, cfg->mount, &bsp_sdcard );
}

esp_err_t bsp_sdcard_mount( void )
{
    bsp_sdcard_cfg_t cfg = { 0 };
    return bsp_sdcard_sdmmc_mount( &cfg );
}

esp_err_t bsp_sdcard_unmount( void )
{
    esp_err_t ret = ESP_OK;

    ret |= esp_vfs_fat_sdcard_unmount( BSP_SD_MOUNT_POINT, bsp_sdcard );
    bsp_sdcard = NULL;
    if ( spi_sd_initialized ) {
        ret |= spi_bus_free( BSP_SDSPI_HOST );
        spi_sd_initialized = false;
    }

    bsp_sdcard_power_off();

    return ret;
}

esp_err_t bsp_sdcard_info( size_t *total_size, size_t *used_size )
{
    uint64_t total      = 0;
    uint64_t free_bytes = 0;
    if ( esp_vfs_fat_info( BSP_SD_MOUNT_POINT, &total, &free_bytes ) == ESP_OK ) {
        *total_size = total;
        *used_size  = total - free_bytes;
    }
    return ESP_OK;    
}


#define BSP_SDCARD_MSC_TINYUSE 0

#if ( BSP_SDCARD_MSC_TINYUSE > 0 )
#include "tinyusb.h"
#include "tusb_msc_storage.h"
#endif

#include "sdmmc_cmd.h"

static bool s_usb_msc_initialized = false;

/**
 * @brief SD 카드를 PC의 USB MSC(이동식 디스크)로 활성화하는 함수
 */
esp_err_t bsp_usb_msc_sdcard_enable( void )
{
    // Prevent duplicate initialization if USB MSC is already enabled
    if ( s_usb_msc_initialized ) {
        ESP_LOGW( TAG, "USB MSC activated already" );
        return ESP_OK;
    }

    // [MOST IMPORTANT] If the internal VFS is mounted, unmount it first.
    if ( bsp_sdcard != NULL ) {
        ESP_LOGI( TAG, "unmount sd for msc" );
        esp_err_t err = bsp_sdcard_unmount();
        if ( err != ESP_OK ) {
            ESP_LOGE( TAG, "sd unmount failed" );
            return err;
        }
    }

    // 1. Check whether the SD card has been initialized at the hardware level.
    // bsp_sdcard_mount() also mounts the internal VFS, so initialize only the driver and card manually without VFS.
    if ( bsp_sdcard == NULL ) {
        sdmmc_host_t        sdhost = { 0 };
        sdmmc_slot_config_t sdslot = { 0 };

        bsp_sdcard_get_sdmmc_host( SDMMC_HOST_SLOT_0, &sdhost );
        bsp_sdcard_sdmmc_get_slot( SDMMC_HOST_SLOT_0, &sdslot );

        ESP_RETURN_ON_ERROR( bsp_sdcard_power_on(), TAG, "Failed to power on SD card" );
        sdhost.pwr_ctrl_handle = pwr_ctrl_handle;

        // SD 하드웨어 컨트롤러 초기화 및 물리 카드 인식
        ESP_ERROR_CHECK( sdhost.init() );
        ESP_ERROR_CHECK( sdmmc_host_init_slot( sdhost.slot, &sdslot ) );

        bsp_sdcard = malloc( sizeof( sdmmc_card_t ) );
        if ( bsp_sdcard == NULL ) {
            ESP_LOGE( TAG, "SD 카드 구조체 메모리 할당 실패" );
            return ESP_ERR_NO_MEM;
        }
        ESP_ERROR_CHECK( sdmmc_card_init( &sdhost, bsp_sdcard ) );
    }
#if ( BSP_SDCARD_MSC_TINYUSE > 0 )
    // 2. Install the TinyUSB driver
    const tinyusb_config_t tusb_cfg = {
        .device_descriptor = NULL,
        .string_descriptor = NULL,
        .external_phy      = false
    };
    ESP_ERROR_CHECK( tinyusb_driver_install( &tusb_cfg ) );

    // 3. Connect the TinyUSB MSC storage to the SD card initialized above

    const tinyusb_config_msc_t msc_cfg = {
        .pdrv       = 0,
        .sdmmc_card = bsp_sdcard // 전역 sdmmc_card_t 핸들 전달
    };
    ESP_ERROR_CHECK( tusb_msc_storage_init( &msc_cfg ) );

    s_usb_msc_initialized = true;
    ESP_LOGI( TAG, "USB MSC initialized successfully. SD card can be recognized by the PC." );
#endif
    return ESP_OK;
}

/**
 * @brief USB MSC 연결을 종료하고 필요한 경우 다시 내부 마운트로 복원 가능한 상태로 만드는 함수
 */
esp_err_t bsp_usb_msc_sdcard_disable( void )
{
    if ( !s_usb_msc_initialized ) {
        return ESP_OK;
    }

    // Uninstall the TinyUSB driver (this also deinitializes msc_storage internally).
    // Note: Check whether tinyusb_driver_uninstall() is supported in the current ESP-IDF version.
    // If it is unsupported, stopping the driver or rebooting to switch modes is safer.

    // Release the allocated SD card physical resources
    if ( bsp_sdcard ) {
        if ( bsp_sdcard->host.flags & SDMMC_HOST_FLAG_DEINIT_ARG ) {
            bsp_sdcard->host.deinit_p( bsp_sdcard->host.slot );
        }
        else {
            bsp_sdcard->host.deinit();
        }
        free( bsp_sdcard );
        bsp_sdcard = NULL;
    }

    bsp_sdcard_power_off();
    s_usb_msc_initialized = false;
    ESP_LOGI( TAG, "USB MSC disabled" );
    return ESP_OK;
}