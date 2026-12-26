// SPDX-License-Identifier: GPL-2.0-only
/*
 * Apple S5L8930 (plat-a4) GPIO driver + GPIOIC interrupt controller
 *
 * Based on openiboot plat-a4/gpio.h register map.
 * Not derived from Asahi Linux code.
 *
 * GPIO block at 0xBFA00000. Each pin occupies one 32-bit register at
 * offset 4 * pin:
 *
 *   bit 0   : DATA        (input level / output value)
 *   bits 1-3: MODE        (1 = output, 0 = input)
 *   bit 9   : INPUT_ENABLE
 *
 * GPIOIC (interrupt controller) registers are at offset 0x800+ from the
 * same base, per group of 32 pins (group = pin >> 5):
 *
 *   0x800 + 4*group : GPIOIC_DISABLE  (interrupt enable clear)
 *   0x840 + 4*group : GPIOIC_ENABLE   (interrupt enable set)
 *   0x880 + 4*group : GPIOIC_INTSTS   (interrupt status, write 1 to clear)
 *
 * All pins in a group share one interrupt line that goes to VIC3 local 20
 * (GPIO_INTERRUPT 0x74 = IRQ 116).
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/gpio/driver.h>
#include <linux/irq.h>
#include <linux/io.h>
#include <linux/err.h>

struct s5l8930_gpio {
	struct gpio_chip chip;
	void __iomem *base;
	int parent_irq;
};

#define REG_GPIO(pin)		(4 * (pin))
#define REG_GPIO_DATA		BIT(0)
#define REG_GPIO_MODE		GENMASK(3, 1)
#define REG_GPIO_MODE_OUT	1
#define REG_GPIO_MODE_IRQ_RISING	0x8
#define REG_GPIO_MODE_IRQ_FALLING	0xa
#define REG_GPIO_MODE_IRQ_BOTH		0xc
#define REG_GPIO_INPUT_ENABLE	BIT(9)

/* Pin pull configuration: bits 8:7 (match openiboot gpio_pulldown_configure) */
#define REG_GPIO_PULL_MASK	GENMASK(8, 7)
#define REG_GPIO_PULL_DISABLE	0
#define REG_GPIO_PULL_DOWN	1
#define REG_GPIO_PULL_UP	3

#define REG_GPIOIC_DISABLE(pin)	(0x800 + 4 * ((pin) >> 5))
#define REG_GPIOIC_ENABLE(pin)	(0x840 + 4 * ((pin) >> 5))
#define REG_GPIOIC_INTSTS(pin)	(0x880 + 4 * ((pin) >> 5))

#define GPIO_NUM_GROUPS		7

static void s5l8930_gpio_set_pull(struct s5l8930_gpio *g, unsigned int pin,
				  u32 pull)
{
	u32 reg = readl_relaxed(g->base + REG_GPIO(pin));

	reg &= ~REG_GPIO_PULL_MASK;
	reg |= FIELD_PREP(REG_GPIO_PULL_MASK, pull);
	writel_relaxed(reg, g->base + REG_GPIO(pin));
}

/*
 * K48 physical buttons on GPIO0..GPIO4 (schematic 051-8245):
 * HOME, POWER, VOL+, VOL- are active-low push buttons; RINGER is a switch.
 * Log every edge to the kernel console so the mapping can be verified
 * before any userspace button daemon is running.
 */
static const char * const s5l8930_button_names[] = {
	"HOME", "POWER", "VOL+", "VOL-", "RINGER",
};

static void s5l8930_gpio_log_button(struct s5l8930_gpio *g, unsigned int pin)
{
	u32 level;

	if (pin >= ARRAY_SIZE(s5l8930_button_names))
		return;

	level = readl_relaxed(g->base + REG_GPIO(pin)) & REG_GPIO_DATA;
	if (pin < 4)
		pr_err("ipad1-button: %s (GPIO%u) %s (level=%u)\n",
		       s5l8930_button_names[pin], pin,
		       level ? "released" : "PRESSED", level);
	else
		pr_err("ipad1-button: %s (GPIO%u) level=%u\n",
		       s5l8930_button_names[pin], pin, level);
}

static int s5l8930_gpio_get_direction(struct gpio_chip *chip,
				      unsigned int offset)
{
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	u32 reg;

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	if (FIELD_GET(REG_GPIO_MODE, reg) == REG_GPIO_MODE_OUT)
		return GPIO_LINE_DIRECTION_OUT;
	return GPIO_LINE_DIRECTION_IN;
}

static int s5l8930_gpio_get(struct gpio_chip *chip, unsigned int offset)
{
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	u32 reg;
	int value;

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	value = !!(reg & REG_GPIO_DATA);
	return value;
}

static int s5l8930_gpio_set(struct gpio_chip *chip, unsigned int offset,
			    int value)
{
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	u32 reg;

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	reg &= ~REG_GPIO_DATA;
	if (value)
		reg |= REG_GPIO_DATA;
	writel_relaxed(reg, g->base + REG_GPIO(offset));
	return 0;
}

static int s5l8930_gpio_direction_input(struct gpio_chip *chip,
					unsigned int offset)
{
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	u32 reg;

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	reg &= ~REG_GPIO_MODE;
	reg &= ~REG_GPIO_INPUT_ENABLE;
	writel_relaxed(reg, g->base + REG_GPIO(offset));

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	reg |= REG_GPIO_INPUT_ENABLE;
	writel_relaxed(reg, g->base + REG_GPIO(offset));
	return 0;
}

static int s5l8930_gpio_direction_output(struct gpio_chip *chip,
					 unsigned int offset, int value)
{
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	u32 reg;

	reg = readl_relaxed(g->base + REG_GPIO(offset));
	reg &= ~REG_GPIO_MODE;
	reg |= FIELD_PREP(REG_GPIO_MODE, REG_GPIO_MODE_OUT);
	if (value)
		reg |= REG_GPIO_DATA;
	else
		reg &= ~REG_GPIO_DATA;
	writel_relaxed(reg, g->base + REG_GPIO(offset));
	return 0;
}

static const struct gpio_chip s5l8930_gpio_chip = {
	.label			= "s5l8930-gpio",
	.owner			= THIS_MODULE,
	.get_direction		= s5l8930_gpio_get_direction,
	.get			= s5l8930_gpio_get,
	.set			= s5l8930_gpio_set,
	.direction_input	= s5l8930_gpio_direction_input,
	.direction_output	= s5l8930_gpio_direction_output,
	.base			= -1,
	.can_sleep		= false,
};

/* ---- interrupt controller ---- */

static void s5l8930_gpio_irq_ack(struct irq_data *d)
{
	struct gpio_chip *gc = irq_data_get_irq_chip_data(d);
	struct s5l8930_gpio *g = gpiochip_get_data(gc);
	unsigned int pin = irqd_to_hwirq(d);

	writel_relaxed(BIT(pin % 32), g->base + REG_GPIOIC_INTSTS(pin));
}

static void s5l8930_gpio_irq_mask(struct irq_data *d)
{
	struct gpio_chip *gc = irq_data_get_irq_chip_data(d);
	struct s5l8930_gpio *g = gpiochip_get_data(gc);
	unsigned int pin = irqd_to_hwirq(d);

	writel_relaxed(BIT(pin % 32), g->base + REG_GPIOIC_DISABLE(pin));
}

static void s5l8930_gpio_irq_unmask(struct irq_data *d)
{
	struct gpio_chip *gc = irq_data_get_irq_chip_data(d);
	struct s5l8930_gpio *g = gpiochip_get_data(gc);
	unsigned int pin = irqd_to_hwirq(d);
	u32 gpio_reg;

	gpio_reg = readl_relaxed(g->base + REG_GPIO(pin));
	if ((gpio_reg & 0x0c) == 0x04)
		writel_relaxed(BIT(pin % 32),
			       g->base + REG_GPIOIC_INTSTS(pin));
	writel_relaxed(BIT(pin % 32), g->base + REG_GPIOIC_ENABLE(pin));
	if (pin == 21)
		dev_info(g->chip.parent,
			 "ATN GPIOIC unmask: enable=0x%08x status=0x%08x\n",
			 readl_relaxed(g->base + REG_GPIOIC_ENABLE(pin)),
			 readl_relaxed(g->base + REG_GPIOIC_INTSTS(pin)));
}

static int s5l8930_gpio_irq_set_type(struct irq_data *d, unsigned int type)
{
	struct gpio_chip *chip = irq_data_get_irq_chip_data(d);
	struct s5l8930_gpio *g = gpiochip_get_data(chip);
	unsigned int pin = irqd_to_hwirq(d);
	u32 reg, mode;

	switch (type) {
	case IRQ_TYPE_EDGE_FALLING:
		mode = REG_GPIO_MODE_IRQ_FALLING;
		break;
	case IRQ_TYPE_EDGE_RISING:
		mode = REG_GPIO_MODE_IRQ_RISING;
		break;
	case IRQ_TYPE_EDGE_BOTH:
		mode = REG_GPIO_MODE_IRQ_BOTH;
		break;
	default:
		return -EINVAL;
	}

	reg = readl_relaxed(g->base + REG_GPIO(pin));
	reg &= ~REG_GPIO_MODE;
	reg |= mode | REG_GPIO_INPUT_ENABLE;
	writel_relaxed(reg, g->base + REG_GPIO(pin));

	return 0;
}

static const struct irq_chip s5l8930_gpio_irqchip = {
	.name		= "s5l8930-gpio",
	.irq_ack	= s5l8930_gpio_irq_ack,
	.irq_mask	= s5l8930_gpio_irq_mask,
	.irq_unmask	= s5l8930_gpio_irq_unmask,
	.irq_set_type	= s5l8930_gpio_irq_set_type,
	.flags		= IRQCHIP_IMMUTABLE,
};

static void s5l8930_gpio_irq_handler(struct irq_desc *desc)
{
	struct irq_chip *chip = irq_desc_get_chip(desc);
	struct s5l8930_gpio *g = irq_desc_get_handler_data(desc);
	int group;
	unsigned long pin;

	chained_irq_enter(chip, desc);
	dev_info_ratelimited(g->chip.parent, "GPIOIC parent IRQ %d entered\n",
			     irq_desc_get_irq(desc));

	for (group = 0; group < GPIO_NUM_GROUPS; group++) {
		unsigned long group_stat;
		group_stat = readl_relaxed(g->base + REG_GPIOIC_INTSTS(group * 32));
		if (!group_stat)
			continue;

		if (group == 0) {
			unsigned long btns = group_stat & 0x1f;
			unsigned long btn;

			for_each_set_bit(btn, &btns, 5)
				s5l8930_gpio_log_button(g, btn);
		}

		dev_info_ratelimited(g->chip.parent,
				     "GPIOIC IRQ %d group %d pending 0x%08lx\n",
				     irq_desc_get_irq(desc), group, group_stat);

		for_each_set_bit(pin, &group_stat, 32)
			generic_handle_domain_irq(g->chip.irq.domain,
						  group * 32 + pin);

		writel_relaxed(group_stat, g->base + REG_GPIOIC_INTSTS(group * 32));
	}

	chained_irq_exit(chip, desc);
}

/* ---- probe & register ---- */

static int s5l8930_gpio_probe(struct platform_device *pdev)
{
	struct s5l8930_gpio *g;
	struct resource *res;
	struct gpio_irq_chip *girq;
	u32 npins;
	int ret;

	g = devm_kzalloc(&pdev->dev, sizeof(*g), GFP_KERNEL);
	if (!g)
		return -ENOMEM;

	platform_set_drvdata(pdev, g);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	g->base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(g->base))
		return PTR_ERR(g->base);

	if (of_property_read_u32(pdev->dev.of_node, "apple,npins", &npins))
		npins = 224;

	/* Enable pull-ups requested by the board (K48 button pins GPIO0..4). */
	for (int i = 0;
	     i < of_property_count_u32_elems(pdev->dev.of_node,
					     "apple,pullup-pins"); i++) {
		u32 pin;

		if (!of_property_read_u32_index(pdev->dev.of_node,
						"apple,pullup-pins", i, &pin) &&
		    pin < npins) {
			s5l8930_gpio_set_pull(g, pin, REG_GPIO_PULL_UP);
			dev_info(&pdev->dev,
				 "GPIO%u pull-up enabled (level=%u)\n", pin,
				 (u32)(readl_relaxed(g->base + REG_GPIO(pin)) &
				       REG_GPIO_DATA));
		}
	}

	g->chip = s5l8930_gpio_chip;
	g->chip.ngpio = npins;
	g->chip.parent = &pdev->dev;

	girq = &g->chip.irq;
	gpio_irq_chip_set_chip(girq, &s5l8930_gpio_irqchip);
	girq->parent_handler = s5l8930_gpio_irq_handler;
	girq->num_parents = 1;
	girq->parents = devm_kcalloc(&pdev->dev, 1, sizeof(*girq->parents),
				     GFP_KERNEL);
	if (!girq->parents)
		return -ENOMEM;

	/* Get parent IRQ from DT (GPIO block's interrupt to VIC3) */
	g->parent_irq = of_irq_get(pdev->dev.of_node, 0);
	if (g->parent_irq < 0)
		return g->parent_irq;
	*girq->parents = g->parent_irq;
	girq->parent_handler_data = g;
	girq->default_type = IRQ_TYPE_NONE;
	girq->handler = handle_edge_irq;

	ret = devm_gpiochip_add_data(&pdev->dev, &g->chip, g);
	if (ret)
		return ret;

	dev_info(&pdev->dev,
		 "S5L8930 GPIO + IRQ registered (%u pins, parent IRQ %d)\n",
		 npins, g->parent_irq);
	return 0;
}

static const struct of_device_id s5l8930_gpio_of_match[] = {
	{ .compatible = "apple,s5l8930-gpio", },
	{ }
};
MODULE_DEVICE_TABLE(of, s5l8930_gpio_of_match);

static struct platform_driver s5l8930_gpio_driver = {
	.driver = {
		.name = "s5l8930-gpio",
		.of_match_table = s5l8930_gpio_of_match,
	},
	.probe = s5l8930_gpio_probe,
};
module_platform_driver(s5l8930_gpio_driver);

MODULE_DESCRIPTION("Apple S5L8930 GPIO + GPIOIC interrupt controller");
MODULE_LICENSE("GPL v2");
