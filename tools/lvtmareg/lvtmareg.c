// SPDX-License-Identifier: GPL-2.0
/*
 * lvtmareg - debugfs register peek/poke helper for radeon RV610 (M74)
 *
 * Maps PCI BAR 2 (MMIO) of the Radeon device and exposes a single debugfs
 * file:
 *
 *   write "0xOFFSET"          -> select a register for reading
 *   write "0xOFFSET 0xVALUE"  -> write VALUE to register OFFSET
 *   read                      -> read the selected register
 *
 * Note: on this hardware BAR 0 is VRAM (256 MB), not MMIO. BAR 2 is the
 * 64 KB MMIO window. Writing arbitrary GPU registers can hang the machine;
 * use with care.
 */

#include <linux/module.h>
#include <linux/pci.h>
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>

static void __iomem *bar;
static struct pci_dev *gpdev;
static struct dentry *dent;
static u32 cur_off;

static int reg_show(struct seq_file *s, void *v)
{
	seq_printf(s, "0x%08x\n", ioread32(bar + cur_off));
	return 0;
}

static int reg_open(struct inode *inode, struct file *file)
{
	return single_open(file, reg_show, NULL);
}

static ssize_t reg_write(struct file *file, const char __user *ubuf,
			 size_t len, loff_t *ppos)
{
	char buf[64];
	unsigned int off, val;
	int n;

	if (len >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, len))
		return -EFAULT;
	buf[len] = 0;

	n = sscanf(buf, "%x %x", &off, &val);
	if (n < 1)
		return -EINVAL;
	cur_off = off;
	if (n == 2)
		iowrite32(val, bar + off);
	return len;
}

static const struct file_operations reg_fops = {
	.owner = THIS_MODULE,
	.open = reg_open,
	.read = seq_read,
	.write = reg_write,
	.llseek = seq_lseek,
	.release = single_release,
};

static int __init lvtmareg_init(void)
{
	gpdev = pci_get_device(PCI_VENDOR_ID_ATI, 0x94c8, NULL);
	if (!gpdev)
		return -ENODEV;
	bar = pci_iomap(gpdev, 2, 0);
	if (!bar) {
		pci_dev_put(gpdev);
		return -ENOMEM;
	}
	dent = debugfs_create_file("lvtmareg", 0600, NULL, NULL, &reg_fops);
	if (!dent) {
		pci_iounmap(gpdev, bar);
		pci_dev_put(gpdev);
		return -ENOMEM;
	}
	pr_info("lvtmareg: ready\n");
	return 0;
}

static void __exit lvtmareg_exit(void)
{
	debugfs_remove(dent);
	pci_iounmap(gpdev, bar);
	pci_dev_put(gpdev);
	pr_info("lvtmareg: removed\n");
}

module_init(lvtmareg_init);
module_exit(lvtmareg_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Radeon RV610 BAR2 register read/write debugfs helper");
