/*
 * pthread_TIM_ADC_PWM_FF.c
 *
 * BeagleBone Black - threads POSIX temps reel (SCHED_FIFO)
 *
 *   thread periodique (clock_nanosleep en temps absolu, SCHED_FIFO 80)
 *   (remplace le timer POSIX SIGEV_THREAD de la version _avant)
 *        |  cv0
 *        v
 *   thread0 : bascule le GPIO P9_12 (LED / oscilloscope) avec libgpiod v2
 *        |  cv1
 *        v
 *   thread1 : lit le potentiometre sur l'ADC (AIN3 = P9_38)
 *        |  cv2
 *        v
 *   thread2 : met a jour le rapport cyclique de la PWM (EHRPWM1A = P9_14)
 *
 * Le thread principal (non temps reel) affiche l'etat et attend 'q'.
 *
 * Usage : sudo ./pthread_TIM_ADC_PWM_FF [periode_ms] [sim]  (100 ms par defaut)
 *         "sim" remplace l'ADC par un potentiometre simule (rampe 0..4095..0)
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdatomic.h>
#include <errno.h>
#include <limits.h>
#include <dirent.h>
#include <termios.h>
#include <time.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <gpiod.h>                     /* libgpiod v2 */

/* ------------------------- configuration ------------------------- */
#define PERIOD_MS_DEFAULT 100          /* periode du timer               */
#define ADC_CHANNEL       3            /* AIN3 = P9_38                   */
#define ADC_MAX           4095         /* ADC 12 bits                    */
#define ADC_VREF          1.8          /* pleine echelle de l'ADC (V)    */
#ifndef PWM_PERIOD_NS                  /* maquette moteur : -DPWM_PERIOD_NS=10000000 */
#define PWM_PERIOD_NS     1000000      /* 1 ms -> PWM a 1 kHz            */
#endif
#define PWM_DEV_TAG       "48302200"   /* EHRPWM1 (P9_14 / P9_16)        */
#define PWM_CHANNEL       0            /* 0 = PWM1A = P9_14              */
#ifndef GPIO_LINE_NAME                 /* autre broche : -DGPIO_LINE_NAME='"P8_12"' */
#define GPIO_LINE_NAME    "P9_12"      /* LED basculee a chaque periode  */
#endif
#define PRIO_TIMER        80           /* priorite SCHED_FIFO du timer   */
#define PRIO_THREADS      70           /* priorite SCHED_FIFO des taches */
#define RT_STACK_SIZE     (128 * 1024)
#define SIM_STEP          82           /* mode "sim" : pas du potentiometre
                                        * simule par periode (0->4095 en
                                        * 50 periodes, soit 5 s a 100 ms) */

#ifndef PWM_CLASS_DIR
#define PWM_CLASS_DIR "/sys/class/pwm"
#endif
#ifndef IIO_DIR
#define IIO_DIR "/sys/bus/iio/devices"
#endif

/* --------------------------- variables --------------------------- */

static pthread_cond_t cv0, cv1, cv2;
static pthread_mutex_t lock;
static int go0, go1, go2;              /* predicats des 3 conditions     */

static atomic_int running = 1;
static volatile sig_atomic_t stop_req;

static int use_rt = 1;                 /* 0 si SCHED_FIFO est refuse     */
static int sim_adc;                    /* 1 : potentiometre simule       */
static pthread_attr_t attr_timer, attr_thr;

static struct gpiod_line_request *gpio_req;   /* ligne GPIO (libgpiod v2) */
static unsigned int gpio_offset;
static int adc_fd = -1, pwm_fd = -1;
static char pwm_dir[PATH_MAX];

static atomic_int  g_adc;              /* derniere valeur brute de l'ADC */
static atomic_int  g_duty_ns;          /* dernier rapport cyclique (ns)  */
static atomic_long g_cycles;           /* nombre de periodes executees   */
static atomic_long g_dev_max_us;       /* ecart max sur la periode (us)  */
static atomic_long g_dev_max_cycle;    /* numero du cycle ou ce max a eu lieu */
static atomic_long g_over1ms;          /* nb de periodes avec ecart > 1 ms */
static long period_ns;

/* ----------------------------- GPIO ------------------------------ */
/* libgpiod v2 : cherche la ligne par son nom ("P9_12") sur tous les
 * gpiochip et la demande en sortie, niveau bas.                      */
static int gpio_init(const char *name)
{
	size_t len = strlen(name);

	for (int c = 0; c < 8 && !gpio_req; c++) {
		char path[32];
		struct gpiod_chip *chip;
		struct gpiod_chip_info *ci;
		int found = -1;

		snprintf(path, sizeof(path), "/dev/gpiochip%d", c);
		chip = gpiod_chip_open(path);
		if (!chip)
			continue;

		ci = gpiod_chip_get_info(chip);
		size_t nlines = ci ? gpiod_chip_info_get_num_lines(ci) : 0;

		if (ci)
			gpiod_chip_info_free(ci);
		for (size_t i = 0; i < nlines && found < 0; i++) {
			struct gpiod_line_info *li = gpiod_chip_get_line_info(chip, i);
			const char *n = li ? gpiod_line_info_get_name(li) : NULL;

			/* accepte "P9_12" et "P9_12 [xxx]" */
			if (n && strncmp(n, name, len) == 0 &&
			    (n[len] == '\0' || n[len] == ' '))
				found = (int)i;
			if (li)
				gpiod_line_info_free(li);
		}

		if (found >= 0) {
			struct gpiod_line_settings *ls = gpiod_line_settings_new();
			struct gpiod_line_config *lc = gpiod_line_config_new();
			struct gpiod_request_config *rc = gpiod_request_config_new();

			gpio_offset = (unsigned int)found;
			if (ls && lc && rc) {
				gpiod_line_settings_set_direction(ls, GPIOD_LINE_DIRECTION_OUTPUT);
				gpiod_line_settings_set_output_value(ls, GPIOD_LINE_VALUE_INACTIVE);
				gpiod_line_config_add_line_settings(lc, &gpio_offset, 1, ls);
				gpiod_request_config_set_consumer(rc, "tp_pthread");
				gpio_req = gpiod_chip_request_lines(chip, rc, lc);
			}
			if (rc)
				gpiod_request_config_free(rc);
			if (lc)
				gpiod_line_config_free(lc);
			if (ls)
				gpiod_line_settings_free(ls);
		}
		/* la requete garde son propre descripteur : on peut fermer le chip */
		gpiod_chip_close(chip);
	}
	return gpio_req ? 0 : -1;
}

static void gpio_set(int value)
{
	if (!gpio_req)
		return;
	gpiod_line_request_set_value(gpio_req, gpio_offset,
				     value ? GPIOD_LINE_VALUE_ACTIVE
					   : GPIOD_LINE_VALUE_INACTIVE);
}

/* ------------------------------ ADC ------------------------------ */
static int adc_init(void)
{
	char path[PATH_MAX];

	for (int d = 0; d < 4; d++) {
		snprintf(path, sizeof(path), "%s/iio:device%d/in_voltage%d_raw",
			 IIO_DIR, d, ADC_CHANNEL);
		adc_fd = open(path, O_RDONLY | O_CLOEXEC);
		if (adc_fd >= 0) {
			printf("ADC  : %s\n", path);
			return 0;
		}
	}
	fprintf(stderr, "ADC  : in_voltage%d_raw introuvable dans %s\n",
		ADC_CHANNEL, IIO_DIR);
	return -1;
}

/* Le fichier reste ouvert : pread() a l'offset 0 relance une conversion */
static int adc_read(void)
{
	char buf[16];
	ssize_t n = pread(adc_fd, buf, sizeof(buf) - 1, 0);

	if (n <= 0)
		return -1;
	buf[n] = '\0';
	return atoi(buf);
}

/* ------------------------------ PWM ------------------------------ */
static int write_str(const char *dir, const char *file, const char *val)
{
	char path[PATH_MAX + 32];

	snprintf(path, sizeof(path), "%s/%s", dir, file);
	int fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t n = write(fd, val, strlen(val));
	int e = errno;
	close(fd);
	errno = e;
	return n < 0 ? -1 : 0;
}

static int pwm_init(void)
{
	char chip[PATH_MAX + 32] = "", real[PATH_MAX], path[PATH_MAX + 32], val[32];
	struct dirent *de;
	DIR *d = opendir(PWM_CLASS_DIR);

	/* le numero de pwmchip change d'un noyau a l'autre : on cherche
	 * celui qui appartient a EHRPWM1 (adresse 48302200)             */
	while (d && (de = readdir(d)) != NULL) {
		if (strncmp(de->d_name, "pwmchip", 7) != 0)
			continue;
		snprintf(path, sizeof(path), "%s/%s", PWM_CLASS_DIR, de->d_name);
		if (realpath(path, real) && strstr(real, PWM_DEV_TAG)) {
			snprintf(chip, sizeof(chip), "%s", path);
			break;
		}
	}
	if (d)
		closedir(d);
	if (!chip[0]) {
		fprintf(stderr, "PWM  : EHRPWM1 (%s.pwm) introuvable dans %s\n"
			"       -> overlay BB-EHRPWM1-P9_14-P9_16 non charge ?\n",
			PWM_DEV_TAG, PWM_CLASS_DIR);
		return -1;
	}

	snprintf(pwm_dir, sizeof(pwm_dir), "%.*s/pwm%d",
		 (int)(sizeof(pwm_dir) - 16), chip, PWM_CHANNEL);
	if (access(pwm_dir, F_OK) != 0) {
		snprintf(val, sizeof(val), "%d", PWM_CHANNEL);
		if (write_str(chip, "export", val) < 0 && errno != EBUSY) {
			perror("PWM  : export");
			return -1;
		}
	}
	/* attend que le noyau ait cree les fichiers du canal */
	snprintf(path, sizeof(path), "%s/duty_cycle", pwm_dir);
	for (int i = 0; i < 50 && access(path, W_OK) != 0; i++)
		usleep(20000);

	write_str(pwm_dir, "duty_cycle", "0");   /* duty <= periode, toujours */
	snprintf(val, sizeof(val), "%d", PWM_PERIOD_NS);
	if (write_str(pwm_dir, "period", val) < 0) {
		perror("PWM  : period");
		return -1;
	}
	write_str(pwm_dir, "duty_cycle", "0");
	if (write_str(pwm_dir, "enable", "1") < 0) {
		perror("PWM  : enable");
		return -1;
	}
	pwm_fd = open(path, O_WRONLY | O_CLOEXEC);
	if (pwm_fd < 0) {
		perror("PWM  : duty_cycle");
		return -1;
	}
	printf("PWM  : %s (periode %d ns)\n", pwm_dir, PWM_PERIOD_NS);
	return 0;
}

static void pwm_set_duty(int duty_ns)
{
	char buf[16];
	int n = snprintf(buf, sizeof(buf), "%d", duty_ns);

	if (pwrite(pwm_fd, buf, n, 0) < 0) {
		/* rien : pas d'affichage dans un thread temps reel */
	}
}

/* ----------------------- timer et threads ------------------------ */
/* Thread periodique (remplace le timer SIGEV_THREAD) : se reveille a des
 * instants ABSOLUS (CLOCK_MONOTONIC) separes de period_ns, donc sans derive,
 * puis reveille thread0. Il tourne en SCHED_FIFO (priorite PRIO_TIMER).   */
static void *thread_period(void *v)
{
	struct timespec next;

	(void)v;
	clock_gettime(CLOCK_MONOTONIC, &next);
	while (atomic_load(&running)) {
		next.tv_nsec += period_ns;
		while (next.tv_nsec >= 1000000000L) {
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
		if (!atomic_load(&running))
			break;

		pthread_mutex_lock(&lock);
		go0 = 1;
		pthread_cond_signal(&cv0);
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

static void *thread0(void *v) /* GPIO */
{
	struct timespec now, prev = { 0, 0 };
	int level = 0;

	(void)v;
	for (;;) {
		pthread_mutex_lock(&lock);
		while (!go0 && atomic_load(&running))
			pthread_cond_wait(&cv0, &lock);
		go0 = 0;
		pthread_mutex_unlock(&lock);
		if (!atomic_load(&running))
			break;

		/* ------ toggle GPIO ------- */
		level = !level;
		gpio_set(level);

		/* ecart entre la periode reelle et la periode demandee */
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (prev.tv_sec || prev.tv_nsec) {
			long long dt = (now.tv_sec - prev.tv_sec) * 1000000000LL +
				       (now.tv_nsec - prev.tv_nsec);
			long dev = (long)(llabs(dt - period_ns) / 1000);

			if (dev > atomic_load(&g_dev_max_us)) {
				atomic_store(&g_dev_max_us, dev);
				atomic_store(&g_dev_max_cycle, atomic_load(&g_cycles));
			}
			if (dev > 1000)
				atomic_fetch_add(&g_over1ms, 1);
		}
		prev = now;
		atomic_fetch_add(&g_cycles, 1);
		/* -------------------------- */

		pthread_mutex_lock(&lock);
		go1 = 1;
		pthread_cond_signal(&cv1);
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

static void *thread1(void *v) /* ADC */
{
	int sim = 0, sim_dir = SIM_STEP;   /* potentiometre simule : triangle */

	(void)v;
	for (;;) {
		pthread_mutex_lock(&lock);
		while (!go1 && atomic_load(&running))
			pthread_cond_wait(&cv1, &lock);
		go1 = 0;
		pthread_mutex_unlock(&lock);
		if (!atomic_load(&running))
			break;

		/* ------ read ADC ------- */
		int raw;

		if (sim_adc) {
			/* monte de 0 a 4095 puis redescend, comme un potentiometre
			 * qu'on tournerait d'un bout a l'autre en continu         */
			sim += sim_dir;
			if (sim >= ADC_MAX) {
				sim = ADC_MAX;
				sim_dir = -SIM_STEP;
			} else if (sim <= 0) {
				sim = 0;
				sim_dir = SIM_STEP;
			}
			raw = sim;
		} else {
			raw = adc_read();
		}

		if (raw >= 0)              /* en cas d'erreur : garde l'ancienne */
			atomic_store(&g_adc, raw > ADC_MAX ? ADC_MAX : raw);
		/* ----------------------- */

		pthread_mutex_lock(&lock);
		go2 = 1;
		pthread_cond_signal(&cv2);
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

static void *thread2(void *v) /* PWM */
{
	(void)v;
	for (;;) {
		pthread_mutex_lock(&lock);
		while (!go2 && atomic_load(&running))
			pthread_cond_wait(&cv2, &lock);
		go2 = 0;
		pthread_mutex_unlock(&lock);
		if (!atomic_load(&running))
			break;

		/* ------ update PWM duty ------- */
		int duty = (int)((int64_t)atomic_load(&g_adc) * PWM_PERIOD_NS / ADC_MAX);

		pwm_set_duty(duty);
		atomic_store(&g_duty_ns, duty);
		/* ------------------------------ */
	}
	return NULL;
}

/* --------------------- outils temps reel ------------------------- */
static void make_rt_attr(pthread_attr_t *a, int prio)
{
	struct sched_param sp = { .sched_priority = prio };

	pthread_attr_init(a);
	pthread_attr_setstacksize(a, RT_STACK_SIZE);
	pthread_attr_setschedpolicy(a, SCHED_FIFO);
	pthread_attr_setschedparam(a, &sp);
	/* sans cette ligne, la politique et la priorite sont ignorees */
	pthread_attr_setinheritsched(a, PTHREAD_EXPLICIT_SCHED);
}

static int spawn(pthread_t *t, void *(*fn)(void *), pthread_attr_t *attr)
{
	int err = pthread_create(t, use_rt ? attr : NULL, fn, NULL);

	if (err == EPERM && use_rt) {
		fprintf(stderr, "ATTENTION : SCHED_FIFO refuse (lance avec sudo). "
				"Threads NON temps reel.\n");
		use_rt = 0;
		err = pthread_create(t, NULL, fn, NULL);
	}
	if (err)
		fprintf(stderr, "pthread_create : %s\n", strerror(err));
	return err;
}

static void on_signal(int sig)
{
	(void)sig;
	stop_req = 1;
}

/* ------------------------------ main ----------------------------- */
int main(int argc, char **argv)
{
	pthread_t t0, t1, t2, tp;
	pthread_mutexattr_t ma;
	struct termios tio_old, tio_new;
	int period_ms = PERIOD_MS_DEFAULT;
	int tty = isatty(STDIN_FILENO), watch_stdin = 1;

	if (argc > 1)
		period_ms = atoi(argv[1]);
	if (argc > 2 && strcmp(argv[2], "sim") == 0)
		sim_adc = 1;
	if (period_ms < 1 || period_ms > 10000) {
		fprintf(stderr, "usage : %s [periode_ms entre 1 et 10000] [sim]\n", argv[0]);
		return 1;
	}
	period_ns = period_ms * 1000000L;

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	/* memoire verrouillee en RAM : pas de defaut de page en temps reel */
	if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
		perror("mlockall (continue quand meme)");

	/* --- materiel --- */
	if (adc_init() < 0 || pwm_init() < 0)
		return 1;
	if (gpio_init(GPIO_LINE_NAME) < 0)
		fprintf(stderr, "GPIO : ligne %s indisponible, on continue sans la LED\n",
			GPIO_LINE_NAME);
	else
		printf("GPIO : %s en sortie\n", GPIO_LINE_NAME);

	/* --- synchronisation : mutex a heritage de priorite --- */
	pthread_mutexattr_init(&ma);
	pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT);
	pthread_mutex_init(&lock, &ma);
	pthread_cond_init(&cv0, NULL);
	pthread_cond_init(&cv1, NULL);
	pthread_cond_init(&cv2, NULL);

	/* --- threads temps reel puis timer --- */
	make_rt_attr(&attr_timer, PRIO_TIMER);
	make_rt_attr(&attr_thr, PRIO_THREADS);
	if (spawn(&t0, thread0, &attr_thr) || spawn(&t1, thread1, &attr_thr) ||
	    spawn(&t2, thread2, &attr_thr))
		return 1;
	if (spawn(&tp, thread_period, &attr_timer))   /* le "timer" : 1 thread periodique */
		return 1;

	printf("Periode %d ms, threads %s. %s ; 'q' pour arreter.\n",
	       period_ms, use_rt ? "SCHED_FIFO" : "NON temps reel",
	       sim_adc ? "Potentiometre SIMULE (rampe 0..4095..0)"
		       : "Tourne le potentiometre");

	/* --- clavier sans attendre Entree --- */
	if (tty) {
		tcgetattr(STDIN_FILENO, &tio_old);
		tio_new = tio_old;
		tio_new.c_lflag &= ~(ICANON | ECHO);
		tcsetattr(STDIN_FILENO, TCSANOW, &tio_new);
	}

	/* --- boucle d'affichage (non temps reel) : 5 fois par seconde --- */
	while (!stop_req) {
		struct timeval tv = { 0, 200000 };
		fd_set rfds;

		FD_ZERO(&rfds);
		if (watch_stdin)
			FD_SET(STDIN_FILENO, &rfds);
		if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
			char ch;
			ssize_t n = read(STDIN_FILENO, &ch, 1);

			if (n == 1 && (ch == 'q' || ch == 'Q' || ch == 's' || ch == 'S'))
				break;
			if (n <= 0)
				watch_stdin = 0;   /* stdin ferme : Ctrl-C pour arreter */
		}

		int adc = atomic_load(&g_adc);
		int duty = atomic_load(&g_duty_ns);

		printf("\rADC=%4d (%.3f V)  duty=%5.1f %%  cycles=%ld  ecart max periode=%ld us   ",
		       adc, adc * ADC_VREF / ADC_MAX, 100.0 * duty / PWM_PERIOD_NS,
		       atomic_load(&g_cycles), atomic_load(&g_dev_max_us));
		fflush(stdout);
	}

	/* --- arret propre --- */
	pthread_mutex_lock(&lock);
	atomic_store(&running, 0);
	pthread_cond_broadcast(&cv0);
	pthread_cond_broadcast(&cv1);
	pthread_cond_broadcast(&cv2);
	pthread_mutex_unlock(&lock);
	pthread_join(t0, NULL);
	pthread_join(t1, NULL);
	pthread_join(t2, NULL);
	pthread_join(tp, NULL);   /* peut attendre jusqu'a une periode */

	pwm_set_duty(0);
	write_str(pwm_dir, "enable", "0");
	gpio_set(0);
	if (gpio_req)
		gpiod_line_request_release(gpio_req);
	if (tty)
		tcsetattr(STDIN_FILENO, TCSANOW, &tio_old);

	printf("\nArret : %ld periodes, ecart max sur la periode = %ld us (au cycle %ld), "
	       "periodes avec ecart > 1 ms : %ld. PWM coupee.\n",
	       atomic_load(&g_cycles), atomic_load(&g_dev_max_us),
	       atomic_load(&g_dev_max_cycle), atomic_load(&g_over1ms));
	return 0;
}
