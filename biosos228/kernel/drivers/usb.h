// usb.h — публичный интерфейс USB mass storage.
//
// Поддерживаются OHCI/UHCI/EHCI-контроллеры, найденные через PCI, и
// USB-устройства с интерфейсом Mass Storage (Bulk-Only Transport, SCSI
// READ(10)/WRITE(10)/READ_CAPACITY). Работает на QEMU (usb-storage,
// usb-tablet и т.п.) и на реальном железе, где BIOS оставляет контроллер
// в совместимом (16 бит addressing) состоянии.
#pragma once
#include <stdint.h>
#include "blockdev.h"

#define USB_MAX_LUNS 8

// Инициализация всех найденных USB-контроллеров и LUN.
void usb_init(void);

// Число найденных USB mass storage LUN (0..USB_MAX_LUNS).
uint32_t usb_lun_count(void);

// Блочное устройство для LUN или 0, если LUN нет/не инициализирован.
blockdev_t* usb_blockdev(uint32_t lun);

// Имя LUN вида "USB0", "USB1" и т.д.
const char* usb_lun_name(uint32_t lun);
uint32_t usb_lun_sectors(uint32_t lun);

// Диагностика контроллеров: тип (1=UHCI, 2=OHCI, 3=EHCI), число портов,
// число найденных устройств и сырой статус порта.
uint32_t usb_hc_count(void);
uint8_t  usb_hc_type(uint32_t i);
uint8_t  usb_hc_port_count(uint32_t i);
uint8_t  usb_hc_device_count(uint32_t i);
uint16_t usb_hc_port_status(uint32_t i, uint8_t port);
