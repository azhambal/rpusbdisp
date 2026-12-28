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
 *    Definition of Touch Event Handlers
 */

#ifndef _RPUSBDISP_TOUCH_HANDLERS_H
#define _RPUSBDISP_TOUCH_HANDLERS_H

#include <linux/types.h>

struct usb_device;
struct input_dev;

int touchhandler_register(struct usb_device *udev, struct input_dev **touch);
void touchhandler_send_ts_event(struct input_dev *touch, int x, int y, bool pressed);

#endif
