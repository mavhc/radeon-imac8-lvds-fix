// SPDX-License-Identifier: GPL-2.0
/*
 * radeon_lvds_fix - keep the LVDS link in 4-lane mode on Apple iMac8,1
 *
 * After S3 resume and on some display re-inits, the radeon driver programs
 * the LVTMA block for 3 data lanes per link (18-bit RGB):
 *
 *   0x7b00 (R500_LVTMA_CLOCK_ENABLE)        -> 0x00000000  (good: 0x00000011)
 *   0x7b08 (R600_LVTMA_TRANSMITTER_ENABLE)  -> 0x00001e1e  (good: 0x00003e3e)
 *
 * The bad value clears LNKD03EN (bit 5) and its link-1 counterpart (bit 13),
 * i.e. one of the four data lanes on each link.  This panel is wired for
 * 4 data lanes per link (24-bit RGB).  With only 3 lanes enabled the image
 * is covered in a fixed grid plus moving temporal dither noise.  Writing the
 * two good values restores a clean picture.
 *
 * Something in the resume/first-unblank path re-programs the registers
 * after the initial resume, so this module does not just fix once: it polls
 * once a second and repairs the bad state whenever it appears.  Polling is
 * paused across suspend/hibernate so the module never touches the GPU while
 * it is powered down.
 */

#include <linux/module.h>
#include <linux/pci.h>
#include <linux/io.h>
#include <linux/pm.h>
#include <linux/suspend.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>

#define R600_LVTMA_CLOCK		0x7b00
#define R600_LVTMA_TRANSMITTER_ENABLE	0x7b08

#define CLOCK_GOOD	0x00000011
#define LANES_BAD	0x00001e1e
#define LANES_GOOD	0x00003e3e

static void __iomem *bar;
static struct pci_dev *gpdev;
static struct delayed_work fix_work;
static bool suspended;

static bool enabled = true;
module_param(enabled, bool, 0644);
MODULE_PARM_DESC(enabled, "Repair the LVDS lane configuration (default 1)");

static unsigned int poll_ms = 1000;
module_param(poll_ms, uint, 0644);
MODULE_PARM_DESC(poll_ms, "Poll interval in milliseconds (default 1000)");

static void fix_work_fn(struct work_struct *work)
{
	u32 lanes, clock;

	if (bar && enabled && !suspended) {
		lanes = ioread32(bar + R600_LVTMA_TRANSMITTER_ENABLE);
		if (lanes == LANES_BAD) {
			clock = ioread32(bar + R600_LVTMA_CLOCK);
			iowrite32(CLOCK_GOOD, bar + R600_LVTMA_CLOCK);
			iowrite32(LANES_GOOD,
				  bar + R600_LVTMA_TRANSMITTER_ENABLE);
			pr_info("radeon_lvds_fix: fixed LVDS (0x%08x/0x%08x -> 0x%08x/0x%08x)\n",
				clock, lanes, CLOCK_GOOD, LANES_GOOD);
		}
	}

	if (!suspended)
		schedule_delayed_work(&fix_work,
				      msecs_to_jiffies(max(poll_ms, 100U)));
}

static int radeon_lvds_pm_notify(struct notifier_block *nb,
				 unsigned long action, void *data)
{
	switch (action) {
	case PM_SUSPEND_PREPARE:
	case PM_HIBERNATION_PREPARE:
		suspended = true;
		cancel_delayed_work_sync(&fix_work);
		break;
	case PM_POST_SUSPEND:
	case PM_POST_HIBERNATION:
		suspended = false;
		schedule_delayed_work(&fix_work, msecs_to_jiffies(500));
		break;
	}
	return NOTIFY_OK;
}

static struct notifier_block radeon_lvds_pm_nb = {
	.notifier_call = radeon_lvds_pm_notify,
};

static int __init radeon_lvds_fix_init(void)
{
	gpdev = pci_get_device(PCI_VENDOR_ID_ATI, 0x94c8, NULL);
	if (!gpdev)
		return -ENODEV;
	if (gpdev->subsystem_vendor != PCI_VENDOR_ID_APPLE) {
		pci_dev_put(gpdev);
		return -ENODEV;
	}

	bar = pci_iomap(gpdev, 2, 0);
	if (!bar) {
		pci_dev_put(gpdev);
		return -ENOMEM;
	}

	INIT_DELAYED_WORK(&fix_work, fix_work_fn);
	register_pm_notifier(&radeon_lvds_pm_nb);
	schedule_delayed_work(&fix_work, msecs_to_jiffies(1000));
	pr_info("radeon_lvds_fix: loaded\n");
	return 0;
}

static void __exit radeon_lvds_fix_exit(void)
{
	unregister_pm_notifier(&radeon_lvds_pm_nb);
	suspended = true;
	cancel_delayed_work_sync(&fix_work);
	if (bar)
		pci_iounmap(gpdev, bar);
	pci_dev_put(gpdev);
	pr_info("radeon_lvds_fix: unloaded\n");
}

module_init(radeon_lvds_fix_init);
module_exit(radeon_lvds_fix_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Keep 4-lane LVDS on Apple iMac8,1 (radeon resume dither fix)");
MODULE_AUTHOR("debug session");
