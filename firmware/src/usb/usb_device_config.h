/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#define USB_DEVICE_CONFIG_EHCI 1U
#define USB_DEVICE_CONFIG_NUM 1U
#define USB_DEVICE_CONFIG_ENDPOINTS 7U
#define USB_DEVICE_CONFIG_EHCI_MAX_DTD 16U
#define USB_DEVICE_CONFIG_USE_TASK 0U
#define USB_DEVICE_CONFIG_SELF_POWER 0U
#define USB_DEVICE_CONFIG_LOW_POWER_MODE 1U
#define USB_DEVICE_CONFIG_REMOTE_WAKEUP 0U
#define USB_DEVICE_CONFIG_DETACH_ENABLE 1U
#define USB_DEVICE_CONFIG_SOF_NOTIFICATIONS 1U
#define USB_DEVICE_CONFIG_GET_SOF_COUNT 1U
#define USB_DEVICE_CONFIG_BUFFER_PROPERTY_CACHEABLE 0U
#define DATA_SECTION_IS_CACHEABLE 1U
