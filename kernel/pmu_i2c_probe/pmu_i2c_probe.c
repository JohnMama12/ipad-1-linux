// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal S5L8930 I2C0 probe for the D1815 PMU.
 *
 * Port of the openiboot plat-a4/i2c.c register sequence, using polling
 * instead of the VIC interrupt.
 *
 * On load it reads PMU register 0x14, enables only VLDO_6 (PP3V3_PORT_ACC)
 * by setting bit 0x80 in register 0x14 (voltage register 0x22 is already
 * 0x10 = 3300 mV, matching dock.function-acc_pwr in the k48 DeviceTree),
 * reads the register back, and then dumps all 256 PMU register addresses.
 * The gate register 0x5f is NOT touched in this step.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/delay.h>

#define S5L8930_I2C0_PA		0x83200000
#define S5L8930_GPIO_PA		0xBFA00000
#define S5L8930_PMGR_GATE_PA	0xBF100000
#define S5L8930_CLOCK_GATE_BASE	(S5L8930_PMGR_GATE_PA + 0x1010)
#define S5L8930_I2C0_GATE	0x13

#define I2C_REG_ADDR		0x00
#define I2C_REG_INIT8		0x08
#define I2C_REG_STAT		0x0c
#define I2C_REG_REG		0x10
#define I2C_REG_14		0x14
#define I2C_REG_LEN		0x18
#define I2C_REG_DATA		0x20
#define I2C_REG_CMD		0x24

#define I2C0_SCL_PORT		0x904
#define I2C0_SDA_PORT		0x903

#define PMU_I2C_ADDR		0xE8	/* 8-bit read address */
#define PMU_REG_LDO_ENABLE	0x14
#define PMU_REG_LDO_ENABLE_EXPECTED	0x7b	/* openiboot: power=7b */
#define PMU_REG_VLDO6_VOLT	0x22	/* VLDO index 5 voltage, expected 0x10 = 3300 mV */
#define PMU_REG_LDO_GATES	0x5f
#define PMU_VLDO6_EN		0x80	/* bit for openiboot LDO index 5 = VLDO_6 */

static bool verbose_xfer;

/* Exact openiboot plat-a4/gpio.c gpio_custom_io(), GPIO base 0xBFA00000. */
static void s5l8930_gpio_custom_io(void __iomem *gpio, int pinport, int mode)
{
	unsigned int pin = pinport & 0x7;
	unsigned int port = (pinport >> 8) & 0xff;
	unsigned int offset = (8 * port + pin) * sizeof(u32);
	u32 bitmask, value, old;

	switch (mode) {
	case 0: /* input */
		value = 0x210; bitmask = 0x27e; break;
	case 1: /* output */
		value = 0x212; bitmask = 0x27e; break;
	case 2: /* clear_output */
		value = 0x212; bitmask = 0x27f; break;
	case 3: /* set_output */
		value = 0x213; bitmask = 0x27f; break;
	case 5:
		value = 0x230 & ~0x10; bitmask = 0x27e; break;
	case 6:
		value = 0x250 & ~0x10; bitmask = 0x27e; break;
	case 7:
		value = 0x270 & ~0x10; bitmask = 0x27e; break;
	default:
		return;
	}

	old = readl(gpio + offset);
	writel((old & ~bitmask) | (value & bitmask), gpio + offset);
}

/* Exact openiboot plat-a4/i2c.c init_i2c() pin/controller init. */
static void s5l8930_i2c_init(void __iomem *i2c, void __iomem *gpio)
{
	int i;

	s5l8930_gpio_custom_io(gpio, I2C0_SDA_PORT, 2);
	for (i = 0; i < 19; i++) {
		s5l8930_gpio_custom_io(gpio, I2C0_SCL_PORT,
				       (i % 2) ? 2 : 0);
		udelay(5);
	}
	s5l8930_gpio_custom_io(gpio, I2C0_SCL_PORT, 5);
	s5l8930_gpio_custom_io(gpio, I2C0_SDA_PORT, 5);

	writel(0x30, i2c + I2C_REG_INIT8);
	writel(0x37, i2c + I2C_REG_STAT);
}

/*
 * Polled equivalent of openiboot i2c_readwrite().  The openiboot interrupt
 * handler reads reg 0x0c, drains the FIFO for reads when bit 0x20 is clear,
 * writes the status back to clear it, and treats bit 0x20 as an error.
 */
static int s5l8930_i2c_xfer(void __iomem *i2c, u8 addr8, u8 reg,
			    u8 *tx_data, int tx_len,
			    u8 *rx_data, int rx_len)
{
	u32 pre, status, base;
	int i;

	if (rx_len > 0x80 || tx_len > 0x80)
		return -EINVAL;

	/* Clear and record any prior pending status. */
	pre = readl(i2c + I2C_REG_STAT);
	if (pre)
		writel(pre, i2c + I2C_REG_STAT);
	udelay(10);
	base = readl(i2c + I2C_REG_STAT);

	writel(addr8 >> 1, i2c + I2C_REG_ADDR);
	writel(0, i2c + I2C_REG_14);
	writel(reg, i2c + I2C_REG_REG);
	writel(rx_len + tx_len, i2c + I2C_REG_LEN);

	for (i = 0; i < tx_len; i++)
		writel(tx_data[i], i2c + I2C_REG_DATA);

	/* bit2 = start/transfer, tx_len != 0 => write command */
	writel(4 | (tx_len ? 1 : 0), i2c + I2C_REG_CMD);

	status = 0;
	for (i = 0; i < 1000; i++) {
		udelay(10);
		status = readl(i2c + I2C_REG_STAT);
		if (status && status != base)
			break;
	}

	if (verbose_xfer)
		pr_info("pmu-i2c: reg 0x%02x status pre=0x%08x base=0x%08x post=0x%08x polls=%d\n",
			reg, pre, base, status, i);

	if (!status || status == base)
		return -ETIMEDOUT;

	if (!(status & 0x20)) {
		for (i = 0; i < rx_len; i++)
			rx_data[i] = readl(i2c + I2C_REG_DATA);
	}

	writel(status, i2c + I2C_REG_STAT);

	return (status & 0x20) ? -EIO : 0;
}

/* Read one PMU register, matching openiboot pmu_get_reg(reg). */
static int s5l8930_pmu_read(void __iomem *i2c, u8 reg, u8 *val)
{
	return s5l8930_i2c_xfer(i2c, PMU_I2C_ADDR, reg, NULL, 0, val, 1);
}

/* Write one PMU register, matching openiboot pmu_write_reg(reg, val). */
static int s5l8930_pmu_write(void __iomem *i2c, u8 reg, u8 val)
{
	return s5l8930_i2c_xfer(i2c, PMU_I2C_ADDR, reg, &val, 1, NULL, 0);
}

static void s5l8930_pmu_dump_all(void __iomem *i2c)
{
	u8 vals[256];
	u8 errs[256];
	int reg, row, col, nerr = 0;
	char line[80];

	memset(errs, 0, sizeof(errs));
	for (reg = 0; reg < 256; reg++) {
		int ret = s5l8930_pmu_read(i2c, reg, &vals[reg]);
		if (ret) {
			errs[reg] = 1;
			vals[reg] = 0;
			nerr++;
		}
	}

	for (row = 0; row < 16; row++) {
		int n = 0;
		n += scnprintf(line + n, sizeof(line) - n, "%02x:", row * 16);
		for (col = 0; col < 16; col++) {
			int r = row * 16 + col;
			if (errs[r])
				n += scnprintf(line + n, sizeof(line) - n, " --");
			else
				n += scnprintf(line + n, sizeof(line) - n,
						" %02x", vals[r]);
		}
		pr_info("pmu-dump: %s\n", line);
	}
	pr_info("pmu-dump: complete, %d/256 reads failed\n", nerr);
}

static int __init pmu_i2c_probe_init(void)
{
	void __iomem *i2c, *gpio, *gate;
	u32 gate_before, gate_after;
	int retries, ret;
	u8 val = 0, before = 0, after = 0, volt_before = 0, volt_after = 0;
	u8 gates_before = 0, gates_after = 0;

	i2c = ioremap(S5L8930_I2C0_PA, 0x1000);
	gpio = ioremap(S5L8930_GPIO_PA, 0x1000);
	gate = ioremap(S5L8930_CLOCK_GATE_BASE +
		       (S5L8930_I2C0_GATE << 2), 4);
	if (!i2c || !gpio || !gate) {
		pr_err("pmu-i2c: ioremap failed\n");
		ret = -ENOMEM;
		goto out;
	}

	gate_before = readl(gate);
	writel(gate_before | 0xf, gate);
	for (retries = 0; retries < 1000; retries++) {
		gate_after = readl(gate);
		if ((gate_after & 0xf) == ((gate_after >> 4) & 0xf))
			break;
		udelay(10);
	}
	pr_info("pmu-i2c: I2C0 gate 0x%x before=0x%08x after=0x%08x waits=%d\n",
		S5L8930_I2C0_GATE, gate_before, gate_after, retries);

	s5l8930_i2c_init(i2c, gpio);
	pr_info("pmu-i2c: I2C0 regs after init: 00=%08x 08=%08x 0c=%08x\n",
		readl(i2c + I2C_REG_ADDR), readl(i2c + I2C_REG_INIT8),
		readl(i2c + I2C_REG_STAT));

	verbose_xfer = true;
	ret = s5l8930_pmu_read(i2c, PMU_REG_LDO_ENABLE, &before);
	verbose_xfer = false;
	if (ret) {
		pr_err("pmu-i2c: PMU reg 0x%02x read failed: %d\n",
		       PMU_REG_LDO_ENABLE, ret);
		goto out;
	}

	pr_info("pmu-i2c: PMU reg 0x%02x = 0x%02x (openiboot expected 0x%02x) %s\n",
		PMU_REG_LDO_ENABLE, before, PMU_REG_LDO_ENABLE_EXPECTED,
		before == PMU_REG_LDO_ENABLE_EXPECTED ? "MATCH" : "MISMATCH");

	if (s5l8930_pmu_read(i2c, PMU_REG_VLDO6_VOLT, &volt_before))
		volt_before = 0xff;
	if (s5l8930_pmu_read(i2c, PMU_REG_LDO_GATES, &gates_before))
		gates_before = 0xff;
	pr_info("pmu-i2c: VLDO_6 pre-state: 0x14=0x%02x 0x22=0x%02x 0x5f=0x%02x\n",
		before, volt_before, gates_before);

	/* Enable only the VLDO_6 EN bit (0x14 bit 0x80); leave 0x5f untouched. */
	if (!(before & PMU_VLDO6_EN)) {
		u8 new_val = before | PMU_VLDO6_EN;

		ret = s5l8930_pmu_write(i2c, PMU_REG_LDO_ENABLE, new_val);
		if (ret) {
			pr_err("pmu-i2c: VLDO_6 enable write 0x%02x->0x%02x failed: %d\n",
			       before, new_val, ret);
		} else {
			pr_info("pmu-i2c: VLDO_6 enable write 0x%02x->0x%02x OK\n",
				before, new_val);
		}
	} else {
		pr_info("pmu-i2c: VLDO_6 already enabled in 0x14=0x%02x\n", before);
	}

	val = 0;
	if (s5l8930_pmu_read(i2c, PMU_REG_LDO_ENABLE, &after))
		after = 0xff;
	if (s5l8930_pmu_read(i2c, PMU_REG_VLDO6_VOLT, &volt_after))
		volt_after = 0xff;
	if (s5l8930_pmu_read(i2c, PMU_REG_LDO_GATES, &gates_after))
		gates_after = 0xff;
	pr_info("pmu-i2c: VLDO_6 post-state: 0x14=0x%02x 0x22=0x%02x 0x5f=0x%02x (EN bit %s)\n",
		after, volt_after, gates_after,
		(after & PMU_VLDO6_EN) ? "SET" : "CLEAR");

	s5l8930_pmu_dump_all(i2c);
	ret = 0;
out:
	if (gate)
		iounmap(gate);
	if (gpio)
		iounmap(gpio);
	if (i2c)
		iounmap(i2c);
	return ret;
}

static void __exit pmu_i2c_probe_exit(void)
{
}

module_init(pmu_i2c_probe_init);
module_exit(pmu_i2c_probe_exit);

MODULE_DESCRIPTION("Minimal S5L8930 I2C0 D1815 PMU register probe / VLDO_6 enable");
MODULE_LICENSE("GPL");
