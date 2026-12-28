/*
 * RoboPeak USB LCD Display Linux Driver
 * 
 * Copyright (C) 2009 - 2013 RoboPeak Team
 * This file is licensed under the GPL. See LICENSE in the package.
 *
 * http://www.robopeak.net
 *
 * Author: Shikai Chen
 */

#include "inc/common.h"
#include "inc/usbhandlers.h"

#if 0
// File operations for the USB LCD device
static const struct file_operations lcd_fops = {
    .owner =        THIS_MODULE,
    .read =         lcd_read,
    .write =        lcd_write,
    .open =         lcd_open,
    .unlocked_ioctl = lcd_ioctl,
    .release =      lcd_release,
    .llseek =       noop_llseek,
};

// USB class driver information to register the device
static struct usb_class_driver lcd_class = {
    .name =         "usbdisp%d",
    .fops =         &lcd_fops,
    .minor_base =   USBLCD_MINOR,
};
#endif

// Frame rate parameter for display refresh
int fps = 0;
module_param(fps, int, 0444);
MODULE_PARM_DESC(fps, "Specify the frame rate used to refresh the display (override kernel config)");


static int __init usb_disp_init(void)
{
	if (!fps) {
#ifdef CONFIG_RPUSBDISP_FPS
		fps = CONFIG_RPUSBDISP_FPS;
#else
		fps = 16;
#endif
	}

	/* Each USB probe owns its framebuffer and touchscreen. */
	return register_usb_handlers();
}

static void __exit usb_disp_exit(void)
{
	unregister_usb_handlers();
}

module_init(usb_disp_init);
module_exit(usb_disp_exit);

// Module metadata
MODULE_AUTHOR("Shikai Chen <csk@live.com>");
MODULE_DESCRIPTION(DRIVER_VERSION);
MODULE_LICENSE(DRIVER_LICENSE_INFO);
