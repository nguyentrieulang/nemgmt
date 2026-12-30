#include "DeviceMsgFactory.h"
#include "DeviceMsgIds.h"
#include "DeviceStatusReply.h"
#include "ReadGpioReply.h"
#include "ReadFlashIdReply.h"
#include "ReadRdacReply.h"
#include "ReadMax2871Reply.h"
#include "DeviceEmptyRequest.h"
#include "SetGpioRequest.h"
#include "ManualTestGpioRequest.h"
#include "ManualGpioMaskRequest.h"
#include "SetGpioCmdRequest.h"
#include "DacSetFreqRequest.h"
#include "Dac61416SetRequest.h"
#include "Adl4355SetRequest.h"

namespace CCMessage {
	const uint16_t kDeviceMsgIds[30] = {
		MSG_SET_GPIO_ID,           MSG_SET_GPIO_REPLY_ID,
		MSG_SAVE_GPIO_ID,          MSG_SAVE_GPIO_REPLY_ID,
		MSG_READ_GPIO_ID,          MSG_READ_GPIO_REPLY_ID,
		MSG_CLEAR_GPIO_ID,         MSG_CLEAR_GPIO_REPLY_ID,
		MSG_GPIO_RELOAD_ID,        MSG_GPIO_RELOAD_REPLY_ID,
		MSG_MANUAL_TEST_GPIO_ID,    MSG_MANUAL_TEST_GPIO_REPLY_ID,
		MSG_MANUAL_GPIO_MASK_ID,    MSG_MANUAL_GPIO_MASK_REPLY_ID,
		MSG_RESET_SYSTEM_ID,       MSG_RESET_SYSTEM_REPLY_ID,
		MSG_SET_GPIO_CMD_ID,        MSG_SET_GPIO_CMD_REPLY_ID,
		MSG_READ_FLASH_ID,       MSG_READ_FLASH_REPLY_ID,
		MSG_READ_RDAC_ID,          MSG_READ_RDAC_REPLY_ID,
		MSG_READ_MAX2871_ID,       MSG_READ_MAX2871_REPLY_ID,
		MSG_DAC_SET_FREQ_ID,        MSG_DAC_SET_FREQ_REPLY_ID,
		MSG_DAC61416_SET_ID,       MSG_DAC61416_SET_REPLY_ID,
		MSG_ADL4355_SET_ID,        MSG_ADL4355_SET_REPLY_ID,
	};

	std::unique_ptr<IMessage> makeDeviceMessage(uint16_t id) {
		switch (id) {
			// Requests with a VALUE.
			case MSG_SET_GPIO_ID:          return std::make_unique<SetGpioRequest>();
			case MSG_MANUAL_TEST_GPIO_ID:   return std::make_unique<ManualTestGpioRequest>();
			case MSG_MANUAL_GPIO_MASK_ID:   return std::make_unique<ManualGpioMaskRequest>();
			case MSG_SET_GPIO_CMD_ID:       return std::make_unique<SetGpioCmdRequest>();
			case MSG_DAC_SET_FREQ_ID:       return std::make_unique<DacSetFreqRequest>();
			case MSG_DAC61416_SET_ID:      return std::make_unique<Dac61416SetRequest>();
			case MSG_ADL4355_SET_ID:       return std::make_unique<Adl4355SetRequest>();
			// Requests without a VALUE.
			case MSG_SAVE_GPIO_ID:
			case MSG_READ_GPIO_ID:
			case MSG_CLEAR_GPIO_ID:
			case MSG_GPIO_RELOAD_ID:
			case MSG_RESET_SYSTEM_ID:
			case MSG_READ_FLASH_ID:
			case MSG_READ_RDAC_ID:
			case MSG_READ_MAX2871_ID:      return std::make_unique<DeviceEmptyRequest>(id);
			// Replies with data.
			case MSG_READ_GPIO_REPLY_ID:    return std::make_unique<ReadGpioReply>();
			case MSG_READ_FLASH_REPLY_ID: return std::make_unique<ReadFlashIdReply>();
			case MSG_READ_RDAC_REPLY_ID:    return std::make_unique<ReadRdacReply>();
			case MSG_READ_MAX2871_REPLY_ID: return std::make_unique<ReadMax2871Reply>();
			// Status-only replies.
			case MSG_SET_GPIO_REPLY_ID:
			case MSG_SAVE_GPIO_REPLY_ID:
			case MSG_CLEAR_GPIO_REPLY_ID:
			case MSG_GPIO_RELOAD_REPLY_ID:
			case MSG_MANUAL_TEST_GPIO_REPLY_ID:
			case MSG_MANUAL_GPIO_MASK_REPLY_ID:
			case MSG_RESET_SYSTEM_REPLY_ID:
			case MSG_SET_GPIO_CMD_REPLY_ID:
			case MSG_DAC_SET_FREQ_REPLY_ID:
			case MSG_DAC61416_SET_REPLY_ID:
			case MSG_ADL4355_SET_REPLY_ID:  return std::make_unique<DeviceStatusReply>(id);
			default:                      return nullptr;
		}
	}
}
