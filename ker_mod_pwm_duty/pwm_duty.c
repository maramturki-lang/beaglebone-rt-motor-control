/*
 * pwm_duty.c - mesure de la periode et du rapport cyclique d'une PWM
 *              (BeagleBone Black, noyau 6.12)
 *
 * Derive de speed_measure.c (annee derniere). Changements :
 *   - IRQ sur les DEUX fronts : front montant -> periode,
 *     front descendant -> temps haut (Ton)
 *   - /proc/pwm_duty (lecture pour tous) :
 *       period_ns=... high_ns=... duty=xx.xx% n=...
 *   - verrou (raw) entre l'IRQ et la lecture /proc (u64 sur CPU 32 bits)
 *   - IRQF_NO_THREAD : horodatage en interruption materielle, sans thread
 *   - 0 % / 100 % (plus aucun front) : duty donne par le niveau de P9_11
 *   - requete cpu_latency_qos (QOS_LATENCY_US) tant que le module est charge :
 *     le CPU ne descend plus en veille profonde mpu_gate (130 us de reveil),
 *     qui retardait l'horodatage des fronts. 10 us autorise encore WFI (1 us),
 *     comme la desactivation manuelle de state1 ; 0 us (essaye en v2.1)
 *     donnait une gigue de +/-10 us sur la periode mesuree.
 *
 * Materiel (overlay SpeedMmeas.dtbo, inchange) :
 *   entree  : P9_11 (GPIO0_30)  <- fil depuis P9_14 (EHRPWM1A)
 *   sortie  : P8_10 (GPIO2_4)   bascule a chaque front montant (controle)
 */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/spinlock.h>
#include <linux/of.h>
#include <linux/pm_qos.h>

/* --- VARIABLES GLOBALES --- */
static struct gpio_desc *desc_in, *desc_out;
static int irq_num;
static int led;
#define QOS_LATENCY_US 10               /* < 130 us (mpu_gate), > 1 us (WFI) */
static struct pm_qos_request qos_req;  /* latence CPU max demandee */

/* verrou "raw" : le handler tourne en contexte d'interruption materielle
 * (IRQF_NO_THREAD), ou un spinlock_t normal (qui dort sous PREEMPT_RT)
 * est interdit. Sections tres courtes : quelques lectures/ecritures.   */
static DEFINE_RAW_SPINLOCK(meas_lock);
static u64 t_rise;      /* instant du dernier front montant (ns)      */
static u64 period_ns;   /* front montant -> front montant suivant     */
static u64 high_ns;     /* front montant -> front descendant (Ton)    */
static u32 nb_periods;  /* nombre de periodes mesurees                */
static u64 t_edge;      /* instant du dernier front (montant ou non)  */

/* --- HANDLER D'INTERRUPTION --- */
/* Appele sur chaque front. Le niveau lu sur l'entree dit lequel :
 * 1 -> front montant, 0 -> front descendant.
 * IRQF_NO_THREAD : meme sous PREEMPT_RT, ce handler n'est PAS deplace dans
 * un thread noyau (irq/NN-...) ; l'horodatage ne depend donc plus de la
 * priorite d'un thread d'IRQ (plus besoin de chrt).                  */
static irqreturn_t pwm_duty_handler(int irq, void *dev_id)
{
	u64 t = ktime_get_ns();
	int level = gpiod_get_value(desc_in);
	unsigned long flags;

	raw_spin_lock_irqsave(&meas_lock, flags);
	t_edge = t;
	if (level) {
		if (t_rise) {
			period_ns = t - t_rise;
			nb_periods++;
		}
		t_rise = t;
	} else if (t_rise) {
		high_ns = t - t_rise;
	}
	raw_spin_unlock_irqrestore(&meas_lock, flags);

	if (level) {
		led = !led;
		gpiod_set_value(desc_out, led);
	}
	return IRQ_HANDLED;
}

/* --- INTERFACE PROC --- */
static int pwm_duty_show(struct seq_file *m, void *v)
{
	u64 T, H, E;
	u32 n, duty = 0;        /* rapport cyclique en centiemes de % */
	unsigned long flags;

	raw_spin_lock_irqsave(&meas_lock, flags);
	T = period_ns;
	H = high_ns;
	n = nb_periods;
	E = t_edge;
	raw_spin_unlock_irqrestore(&meas_lock, flags);

	/* A 0 % ou 100 % il n'y a plus de fronts : la derniere mesure serait
	 * figee. Plus aucun front depuis 3 periodes -> signal constant,
	 * le rapport cyclique est donne par le niveau de l'entree.         */
	if (T && ktime_get_ns() - E > 3 * T) {
		duty = gpiod_get_value(desc_in) ? 10000 : 0;
		seq_printf(m, "period_ns=%llu high_ns=%llu duty=%u.%02u%% n=%u (signal constant)\n",
			   T, H, duty / 100, duty % 100, n);
		return 0;
	}

	/* division 64 bits : div64_u64 obligatoire sur ARM 32 bits */
	if (T)
		duty = (u32)div64_u64(H * 10000, T);

	seq_printf(m, "period_ns=%llu high_ns=%llu duty=%u.%02u%% n=%u\n",
		   T, H, duty / 100, duty % 100, n);
	return 0;
}

/* --- FONCTION PROBE --- */
static int pwm_duty_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	int ret;

	desc_in = devm_gpiod_get(dev, "inputcapture", GPIOD_IN);
	if (IS_ERR(desc_in))
		return dev_err_probe(dev, PTR_ERR(desc_in), "GPIO d'entree (P9_11)\n");

	desc_out = devm_gpiod_get(dev, "inputcaptureLED", GPIOD_OUT_LOW);
	if (IS_ERR(desc_out))
		return dev_err_probe(dev, PTR_ERR(desc_out), "GPIO de sortie (P8_10)\n");

	irq_num = gpiod_to_irq(desc_in);
	if (irq_num < 0)
		return dev_err_probe(dev, irq_num, "gpiod_to_irq\n");

	ret = devm_request_irq(dev, irq_num, pwm_duty_handler,
			       IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING | IRQF_NO_THREAD,
			       "pwm_duty_irq", NULL);
	if (ret)
		return dev_err_probe(dev, ret, "request_irq\n");

	if (!proc_create_single("pwm_duty", 0444, NULL, pwm_duty_show))
		return -ENOMEM;

	/* en dernier : rien a annuler si une etape precedente echoue */
	cpu_latency_qos_add_request(&qos_req, QOS_LATENCY_US);

	dev_info(dev, "pret : entree P9_11, IRQ %d (2 fronts), /proc/pwm_duty, veille profonde bloquee\n",
		 irq_num);
	return 0;
}

/* --- FONCTION REMOVE --- */
/* L'IRQ et les GPIO (devm_) sont liberes automatiquement apres remove */
static void pwm_duty_remove(struct platform_device *pdev)
{
	cpu_latency_qos_remove_request(&qos_req);
	remove_proc_entry("pwm_duty", NULL);
	dev_info(&pdev->dev, "nettoyage termine, veille profonde de nouveau autorisee\n");
}

/* --- TABLE DE CORRESPONDANCE DEVICE TREE --- */
/* Meme "compatible" que speed_measure : l'overlay deja installe sert tel quel */
static const struct of_device_id pwm_duty_dt_ids[] = {
	{ .compatible = "MP_emb,sm-pulse", },
	{ }
};
MODULE_DEVICE_TABLE(of, pwm_duty_dt_ids);

/* --- DEFINITION DU PILOTE PLATEFORME --- */
static struct platform_driver pwm_duty_driver = {
	.probe = pwm_duty_probe,
	.remove = pwm_duty_remove,
	.driver = {
		.name = "pwm_duty_driver",
		.of_match_table = pwm_duty_dt_ids,
	},
};
module_platform_driver(pwm_duty_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Enitstudent");
MODULE_DESCRIPTION("Mesure periode + rapport cyclique PWM sur P9_11 (BeagleBone Black)");
MODULE_VERSION("2.3");
