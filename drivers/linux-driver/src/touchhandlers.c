/*
 *    RoboPeak USB LCD Display Linux Driver
 *    
 *    Copyright (C) 2009 - 2013 RoboPeak Team
 *    This file is licensed under the GPL. See LICENSE in the package.
 *
 *    http://www.robopeak.net
 *
 *    Author Shikai Chen
 *
 *   ---------------------------------------------------
 *   Touch Event Handlers
 */


#include "inc/common.h"
#include "inc/touchhandlers.h"
#include <linux/usb/input.h>

int touchhandler_register(struct usb_device *udev, struct input_dev **touch)
{
	struct input_dev *input;
	int ret;

	input = input_allocate_device();
	if (!input)
		return -ENOMEM;

	input->name = "RoboPeakUSBDisplayTS";
	input->dev.parent = &udev->dev;
	usb_to_input_id(udev, &input->id);

	input_set_capability(input, EV_KEY, BTN_TOUCH);
	input_set_abs_params(input, ABS_X, 0, RP_DISP_DEFAULT_WIDTH, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, RP_DISP_DEFAULT_HEIGHT, 0, 0);
	input_set_abs_params(input, ABS_PRESSURE, 0, 1, 0, 0);

	ret = input_register_device(input);
	if (ret) {
		input_free_device(input);
		return ret;
	}

	*touch = input;
	return 0;
}

void touchhandler_send_ts_event(struct input_dev *touch, int x, int y, bool pressed)
{
	input_report_key(touch, BTN_TOUCH, pressed);
	if (pressed) {
		input_report_abs(touch, ABS_X, x);
		input_report_abs(touch, ABS_Y, y);
	}
	input_report_abs(touch, ABS_PRESSURE, pressed);
	input_sync(touch);
}
