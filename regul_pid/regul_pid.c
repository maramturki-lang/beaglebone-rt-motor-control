/*
 * regul_pid.c - regulation de vitesse de la maquette moteur (BeagleBone Black)
 *
 *   consigne f_c (Hz d'impulsions encodeur) : potentiometre AIN3 (P9_38)
 *                                             ou valeur fixe (-c), echelon (-e)
 *   mesure   f   = 1e9 / period_ns lu dans /proc/pwm_duty (module pwm_duty, P9_11)
 *   commande u   = u0 (anticipation, table de l'an dernier) + PID(f_c - f)
 *                  bornee 0..10 ms, ecrite dans la PWM EHRPWM1A (P9_14), 100 Hz
 *
 * Un seul thread temps reel (SCHED_FIFO 80, clock_nanosleep en temps absolu)
 * fait toute la boucle. Il n'ecrit dans aucun fichier : les mesures vont dans
 * un tableau prealloue, ecrit en CSV par le thread principal a la fin.
 *
 * Gains par defaut KP = 20000, KI = 300000, KD = 0 : PI valide sur la maquette
 * (erreur de regime ~0, depassement +1..2 % au demarrage, retard de boucle
 * < 100 us sous charge). Boucle OUVERTE : -p 0 -i 0.
 *
 * Usage : sudo ./regul_pid [options]
 *   -p KP     gain proportionnel      (ns de rapport cyclique par Hz d'erreur, defaut 20000)
 *   -i KI     gain integral           (ns par Hz.s, defaut 300000)
 *   -d KD     gain derive             (ns par Hz/s), applique sur la mesure
 *   -F        sans anticipation (PID seul)
 *   -c HZ     consigne fixe en Hz (sinon : potentiometre)
 *   -e HZ:S   echelon : consigne HZ a partir de S secondes (avec -c)
 *   -t MS     periode de la boucle en ms (defaut 100)
 *   -T S      duree en secondes (defaut 0 = jusqu'a 'q' ou Ctrl-C)
 *   -D NOM=V  met la broche NOM (ex. P9_12) en sortie a la valeur V (0/1)
 *             pendant tout le programme (sens du pont en H). Repetable.
 *   -o FICH   fichier CSV (defaut regul.csv)
 *   -N        boucle NON temps reel (SCHED_OTHER), pour comparer
 *   -P NS:T1:T2  perturbation simulee : ajoute NS ns (negatif = freinage) a la
 *             PWM appliquee entre T1 et T2 secondes (test de rejet)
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
#define PROC_FILE      "/proc/pwm_duty"
#define ADC_PATH       "/sys/bus/iio/devices/iio:device0/in_voltage3_raw" /* AIN3 */
#define ADC_MAX        4095
#define ADC_STOP       40              /* potentiometre en dessous -> arret     */
#define PWM_DEV_TAG    "48302200"      /* EHRPWM1 (P9_14)                       */
#define PWM_CLASS_DIR  "/sys/class/pwm"
#define PWM_PERIOD_NS  10000000        /* 10 ms, comme l'an dernier             */
#define DUTY_MAX       PWM_PERIOD_NS
#define PRIO_RT        80
#define MAX_SAMPLES    36000           /* 1 h a 100 ms                          */
#define MAX_DIR        4
#define STOP_LOOPS     3               /* plus d'impulsion depuis 3 boucles -> f = 0 */

/* Table de l'an dernier (libcustomlib.a : x_tab / y_tab), 50 points :
 * periode encodeur (us, a confirmer) -> rapport cyclique (ns, periode 10 ms) */
static const int x_tab[50] = {
	47854, 44938, 42471, 40144, 37995, 36393, 34850, 33034, 31578, 30305,
	29115, 27896, 26961, 25971, 25098, 24221, 23446, 22777, 22036, 21476,
	20750, 20154, 19686, 19099, 18672, 18171, 17851, 17346, 16977, 16526,
	16137, 15872, 15567, 15304, 14945, 14674, 14361, 14054, 13824, 13557,
	13324, 13088, 12862, 12648, 12452, 12278, 12076, 11896, 11734, 11613 };
#define Y0     2160000                 /* y_tab[k] = Y0 + k * YSTEP             */
#define YSTEP  160000
#define F_MIN  (1e6 / 47854.0)         /* 20,9 Hz                               */
#define F_MAX  (1e6 / 11613.0)         /* 86,1 Hz                               */

/* --------------------------- parametres -------------------------- */
/* Gains valides : le moteur repond en 1-2 boucles (gain ~8,7 Hz par ms de PWM) ;
 * KI*gain*dt ~ 0,26 et KP*gain ~ 0,17 : l'erreur diminue d'environ un quart
 * a chaque boucle, sans osciller.
 * D inutile (moteur plus rapide que la boucle) et nuisible (bruit de mesure). */
static double kp = 20000, ki = 300000, kd;
static int use_ff = 1;
static int no_rt;
static double pert_ns, pert_t1 = -1, pert_t2 = -1;
static double f_fixed = -1, f_step = -1, t_step = -1;
static long loop_ns = 100000000L;
static double duration_s;
static const char *csv_name = "regul.csv";

/* --------------------------- etat partage ------------------------ */
struct sample {
	float t_s, f_c, f_m, u0, p, i, d;
	int adc, duty, late_us;
	uint32_t period_ns, n;
};
static struct sample *log_buf;
static atomic_int n_log;
static atomic_int running = 1;
static volatile sig_atomic_t stop_req;
static atomic_int g_adc, g_duty;
static _Atomic float g_fc, g_fm;
static atomic_int g_late_max;

static int adc_fd = -1, pwm_fd = -1;
static char pwm_dir[PATH_MAX];
static struct gpiod_line_request *dir_req[MAX_DIR];
static int n_dir;

/* ------------------------------ E/S ------------------------------ */
static int write_str(const char *dir, const char *file, const char *val)
{
	char path[PATH_MAX + 32];
	int fd, e;
	ssize_t n;

	snprintf(path, sizeof(path), "%s/%s", dir, file);
	fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	n = write(fd, val, strlen(val));
	e = errno;
	close(fd);
	errno = e;
	return n < 0 ? -1 : 0;
}

static int pwm_init(void)
{
	char chip[PATH_MAX + 32] = "", real[PATH_MAX], path[PATH_MAX + 32], val[32];
	struct dirent *de;
	DIR *d = opendir(PWM_CLASS_DIR);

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
		fprintf(stderr, "PWM : EHRPWM1 introuvable (overlay BB-EHRPWM1 ?)\n");
		return -1;
	}
	snprintf(pwm_dir, sizeof(pwm_dir), "%.*s/pwm0", (int)(sizeof(pwm_dir) - 8), chip);
	if (access(pwm_dir, F_OK) != 0 && write_str(chip, "export", "0") < 0 && errno != EBUSY) {
		perror("PWM : export");
		return -1;
	}
	snprintf(path, sizeof(path), "%s/duty_cycle", pwm_dir);
	for (int k = 0; k < 50 && access(path, W_OK) != 0; k++)
		usleep(20000);
	write_str(pwm_dir, "duty_cycle", "0");
	snprintf(val, sizeof(val), "%d", PWM_PERIOD_NS);
	if (write_str(pwm_dir, "period", val) < 0) {
		perror("PWM : period");
		return -1;
	}
	if (write_str(pwm_dir, "enable", "1") < 0) {
		perror("PWM : enable");
		return -1;
	}
	pwm_fd = open(path, O_WRONLY | O_CLOEXEC);
	if (pwm_fd < 0) {
		perror("PWM : duty_cycle");
		return -1;
	}
	return 0;
}

static void pwm_set(int duty_ns)
{
	char buf[16];
	int n = snprintf(buf, sizeof(buf), "%d", duty_ns);

	if (pwrite(pwm_fd, buf, n, 0) < 0) {
		/* pas d'affichage dans le thread temps reel */
	}
}

static int adc_read(void)
{
	char buf[16];
	ssize_t n = pread(adc_fd, buf, sizeof(buf) - 1, 0);

	if (n <= 0)
		return -1;
	buf[n] = '\0';
	return atoi(buf);
}

/* Lit period_ns et n dans /proc/pwm_duty. 0 si OK. */
static int meas_read(unsigned long long *period_ns, unsigned long *n)
{
	char buf[160];
	unsigned long long high;
	double duty;
	int fd = open(PROC_FILE, O_RDONLY | O_CLOEXEC);
	ssize_t r;

	if (fd < 0)
		return -1;
	r = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (r <= 0)
		return -1;
	buf[r] = '\0';
	if (sscanf(buf, "period_ns=%llu high_ns=%llu duty=%lf%% n=%lu",
		   period_ns, &high, &duty, n) != 4)
		return -1;
	return 0;
}

/* Sens du pont en H : met la ligne dont le nom commence par "nom" (ex. P9_12,
 * qui s'appelle "P9_12" ou "P9_11 [uart4_rxd]") en sortie a la valeur v.   */
static int dir_set(const char *nom, int v)
{
	size_t len = strlen(nom);

	for (int c = 0; c < 8; c++) {
		char path[32];
		struct gpiod_chip *chip;
		struct gpiod_chip_info *ci;
		size_t nlines;
		int found = -1;

		snprintf(path, sizeof(path), "/dev/gpiochip%d", c);
		chip = gpiod_chip_open(path);
		if (!chip)
			continue;
		ci = gpiod_chip_get_info(chip);
		nlines = ci ? gpiod_chip_info_get_num_lines(ci) : 0;
		if (ci)
			gpiod_chip_info_free(ci);
		for (size_t k = 0; k < nlines && found < 0; k++) {
			struct gpiod_line_info *li = gpiod_chip_get_line_info(chip, k);
			const char *s = li ? gpiod_line_info_get_name(li) : NULL;

			if (s && strncmp(s, nom, len) == 0 && (s[len] == '\0' || s[len] == ' '))
				found = (int)k;
			if (li)
				gpiod_line_info_free(li);
		}
		if (found >= 0) {
			unsigned int off = (unsigned int)found;
			struct gpiod_line_settings *ls = gpiod_line_settings_new();
			struct gpiod_line_config *lc = gpiod_line_config_new();
			struct gpiod_request_config *rc = gpiod_request_config_new();

			if (ls && lc && rc) {
				gpiod_line_settings_set_direction(ls, GPIOD_LINE_DIRECTION_OUTPUT);
				gpiod_line_settings_set_output_value(ls, v ? GPIOD_LINE_VALUE_ACTIVE
									   : GPIOD_LINE_VALUE_INACTIVE);
				gpiod_line_config_add_line_settings(lc, &off, 1, ls);
				gpiod_request_config_set_consumer(rc, "regul_pid");
				dir_req[n_dir] = gpiod_chip_request_lines(chip, rc, lc);
			}
			if (rc)
				gpiod_request_config_free(rc);
			if (lc)
				gpiod_line_config_free(lc);
			if (ls)
				gpiod_line_settings_free(ls);
			gpiod_chip_close(chip);
			if (!dir_req[n_dir]) {
				fprintf(stderr, "GPIO : %s occupee ou refusee\n", nom);
				return -1;
			}
			printf("Sens : %s (gpiochip%d ligne %u) = %d\n", nom, c, off, v);
			n_dir++;
			return 0;
		}
		gpiod_chip_close(chip);
	}
	fprintf(stderr, "GPIO : ligne %s introuvable\n", nom);
	return -1;
}

/* ------------------------------ calculs -------------------------- */
/* anticipation : frequence voulue -> rapport cyclique, par la table */
static double feedforward(double f)
{
	double t_us;

	if (f <= F_MIN)
		return Y0;
	if (f >= F_MAX)
		return Y0 + 49.0 * YSTEP;
	t_us = 1e6 / f;
	for (int k = 0; k < 49; k++)
		if (t_us <= x_tab[k] && t_us >= x_tab[k + 1])
			return Y0 + YSTEP * (k + (x_tab[k] - t_us) / (double)(x_tab[k] - x_tab[k + 1]));
	return Y0;
}

static double ts_diff_s(const struct timespec *a, const struct timespec *b)
{
	return (a->tv_sec - b->tv_sec) + (a->tv_nsec - b->tv_nsec) / 1e9;
}

/* --------------------- thread temps reel unique ------------------ */
static void *loop_rt(void *v)
{
	struct timespec t0, next, now;
	double integ = 0, f_prev = 0, dt = loop_ns / 1e9;
	unsigned long n_prev = 0;
	int same_n = STOP_LOOPS, first = 1;

	(void)v;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	next = t0;
	while (atomic_load(&running)) {
		struct sample s = { 0 };
		unsigned long long per = 0;
		unsigned long n = 0;
		double f_c, f_m = 0, u0, p, d, u;

		next.tv_nsec += loop_ns;
		while (next.tv_nsec >= 1000000000L) {
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
		clock_gettime(CLOCK_MONOTONIC, &now);
		s.late_us = (int)(ts_diff_s(&now, &next) * 1e6);
		s.t_s = (float)ts_diff_s(&now, &t0);

		/* ---- consigne ---- */
		s.adc = adc_read();
		if (f_fixed >= 0) {
			f_c = (t_step >= 0 && s.t_s >= t_step) ? f_step : f_fixed;
		} else if (s.adc < ADC_STOP) {
			f_c = 0;
		} else {
			f_c = F_MIN + (F_MAX - F_MIN) * s.adc / (double)ADC_MAX;
		}

		/* ---- mesure : une nouvelle impulsion depuis la boucle precedente ? ---- */
		if (meas_read(&per, &n) < 0) {
			atomic_store(&running, 0);      /* module absent : arret */
			stop_req = 1;
			break;
		}
		if (first) {
			n_prev = n;
			first = 0;
		}
		same_n = (n == n_prev) ? same_n + 1 : 0;
		n_prev = n;
		if (same_n < STOP_LOOPS && per > 0)
			f_m = 1e9 / (double)per;
		else
			f_m = 0;                        /* plus d'impulsion : moteur arrete */
		/* premiere impulsion apres un arret : la periode couvre tout l'arret
		 * (ex. 1 s -> 1 Hz). Sous F_MIN/2 ce n'est pas une vitesse de marche. */
		if (f_m < F_MIN / 2)
			f_m = 0;

		/* ---- commande ---- */
		if (f_c <= 0) {
			u0 = p = d = u = 0;
			integ = 0;
		} else if (f_m <= 0) {
			/* demarrage : pas encore de mesure valide (aucune impulsion).
			 * Anticipation seule : sinon l'erreur (= toute la consigne)
			 * gonfle P et I en une boucle et fait depasser la consigne.  */
			u0 = use_ff ? feedforward(f_c) : 0;
			p = d = 0;
			u = u0 + integ;
			if (u > DUTY_MAX)
				u = DUTY_MAX;
		} else {
			double e = f_c - f_m;

			u0 = use_ff ? feedforward(f_c) : 0;
			p = kp * e;
			d = -kd * (f_m - f_prev) / dt;  /* derivee sur la mesure */
			u = u0 + p + integ + ki * e * dt + d;
			/* anti-emballement : on n'integre que si la sortie n'est pas saturee
			 * dans le sens de l'erreur                                        */
			if (!((u > DUTY_MAX && e > 0) || (u < 0 && e < 0)))
				integ += ki * e * dt;
			u = u0 + p + integ + d;
			if (u > DUTY_MAX)
				u = DUTY_MAX;
			if (u < 0)
				u = 0;
		}
		f_prev = f_m;
		/* perturbation simulee : le regulateur ne la connait pas, il ne voit
		 * que son effet sur la vitesse mesuree                             */
		if (f_c > 0 && pert_t1 >= 0 && s.t_s >= pert_t1 && s.t_s < pert_t2) {
			u += pert_ns;
			if (u > DUTY_MAX)
				u = DUTY_MAX;
			if (u < 0)
				u = 0;
		}
		pwm_set((int)u);

		/* ---- journal (memoire seulement) ---- */
		s.f_c = (float)f_c;
		s.f_m = (float)f_m;
		s.u0 = (float)u0;
		s.p = (float)p;
		s.i = (float)integ;
		s.d = (float)d;
		s.duty = (int)u;
		s.period_ns = (uint32_t)(per > 0xffffffffULL ? 0xffffffffULL : per);
		s.n = (uint32_t)n;
		int k = atomic_load(&n_log);
		if (k < MAX_SAMPLES) {
			log_buf[k] = s;
			atomic_store(&n_log, k + 1);
		}
		atomic_store(&g_adc, s.adc);
		atomic_store(&g_duty, s.duty);
		atomic_store(&g_fc, s.f_c);
		atomic_store(&g_fm, s.f_m);
		if (s.late_us > atomic_load(&g_late_max))
			atomic_store(&g_late_max, s.late_us);

		if (duration_s > 0 && s.t_s >= duration_s)
			stop_req = 1;
	}
	return NULL;
}

/* ------------------------------ main ----------------------------- */
static void on_signal(int sig)
{
	(void)sig;
	stop_req = 1;
}

static void usage(const char *p)
{
	fprintf(stderr, "usage : sudo %s [-p KP] [-i KI] [-d KD] [-F] [-c HZ] [-e HZ:S] "
		"[-t MS] [-T S] [-D NOM=V]... [-o fichier.csv] [-N] [-P NS:T1:T2]\n", p);
	exit(1);
}

int main(int argc, char **argv)
{
	struct termios tio_old, tio_new;
	pthread_attr_t attr;
	struct sched_param sp = { .sched_priority = PRIO_RT };
	pthread_t th;
	int opt, tty = isatty(STDIN_FILENO), err;
	FILE *csv;

	while ((opt = getopt(argc, argv, "p:i:d:Fc:e:t:T:D:o:NP:")) != -1) {
		switch (opt) {
		case 'p': kp = atof(optarg); break;
		case 'i': ki = atof(optarg); break;
		case 'd': kd = atof(optarg); break;
		case 'F': use_ff = 0; break;
		case 'c': f_fixed = atof(optarg); break;
		case 'e':
			if (sscanf(optarg, "%lf:%lf", &f_step, &t_step) != 2)
				usage(argv[0]);
			break;
		case 't': loop_ns = atol(optarg) * 1000000L; break;
		case 'T': duration_s = atof(optarg); break;
		case 'D': {
			char nom[32];
			int v;

			if (n_dir >= MAX_DIR || sscanf(optarg, "%31[^=]=%d", nom, &v) != 2)
				usage(argv[0]);
			if (dir_set(nom, v) < 0)
				return 1;
			break;
		}
		case 'o': csv_name = optarg; break;
		case 'N': no_rt = 1; break;
		case 'P':
			if (sscanf(optarg, "%lf:%lf:%lf", &pert_ns, &pert_t1, &pert_t2) != 3)
				usage(argv[0]);
			break;
		default: usage(argv[0]);
		}
	}
	if (loop_ns < 10000000L || loop_ns > 1000000000L ||
	    (t_step >= 0 && f_fixed < 0))
		usage(argv[0]);

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
		perror("mlockall (continue)");
	log_buf = calloc(MAX_SAMPLES, sizeof(*log_buf));
	if (!log_buf)
		return 1;

	adc_fd = open(ADC_PATH, O_RDONLY | O_CLOEXEC);
	if (adc_fd < 0) {
		perror(ADC_PATH);
		return 1;
	}
	{
		unsigned long long per;
		unsigned long n;

		if (meas_read(&per, &n) < 0) {
			fprintf(stderr, "%s illisible : charger le module (sudo insmod pwm_duty.ko)\n",
				PROC_FILE);
			return 1;
		}
	}
	if (pwm_init() < 0)
		return 1;

	printf("Boucle %ld ms, PWM 10 ms, KP=%g KI=%g KD=%g, anticipation %s, consigne %s\n",
	       loop_ns / 1000000L, kp, ki, kd, use_ff ? "oui" : "non",
	       f_fixed >= 0 ? "fixe" : "potentiometre (AIN3)");
	if (kp == 0 && ki == 0 && kd == 0)
		printf("Gains nuls : BOUCLE OUVERTE (anticipation seule)\n");
	if (no_rt)
		printf("Option -N : boucle NON temps reel (SCHED_OTHER)\n");
	printf("'q' ou Ctrl-C pour arreter (la PWM est coupee a la sortie).\n");

	pthread_attr_init(&attr);
	pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
	pthread_attr_setschedparam(&attr, &sp);
	pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
	err = pthread_create(&th, no_rt ? NULL : &attr, loop_rt, NULL);
	if (err == EPERM) {
		fprintf(stderr, "ATTENTION : SCHED_FIFO refuse (lancer avec sudo), boucle NON temps reel\n");
		err = pthread_create(&th, NULL, loop_rt, NULL);
	}
	if (err) {
		fprintf(stderr, "pthread_create : %s\n", strerror(err));
		pwm_set(0);
		return 1;
	}

	if (tty) {
		tcgetattr(STDIN_FILENO, &tio_old);
		tio_new = tio_old;
		tio_new.c_lflag &= ~(ICANON | ECHO);
		tcsetattr(STDIN_FILENO, TCSANOW, &tio_new);
	}
	while (!stop_req) {
		struct timeval tv = { 0, 500000 };
		fd_set rfds;

		FD_ZERO(&rfds);
		FD_SET(STDIN_FILENO, &rfds);
		if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
			char ch;

			if (read(STDIN_FILENO, &ch, 1) == 1 && (ch == 'q' || ch == 'Q'))
				break;
		}
		printf("\rADC=%4d  consigne=%5.1f Hz  mesure=%5.1f Hz  duty=%5.1f %%  retard max=%d us   ",
		       atomic_load(&g_adc), (double)atomic_load(&g_fc), (double)atomic_load(&g_fm),
		       100.0 * atomic_load(&g_duty) / PWM_PERIOD_NS, atomic_load(&g_late_max));
		fflush(stdout);
	}

	atomic_store(&running, 0);
	pthread_join(th, NULL);
	pwm_set(0);
	write_str(pwm_dir, "enable", "0");
	for (int k = 0; k < n_dir; k++)
		gpiod_line_request_release(dir_req[k]);
	if (tty)
		tcsetattr(STDIN_FILENO, TCSANOW, &tio_old);

	csv = fopen(csv_name, "w");
	if (!csv) {
		perror(csv_name);
		return 1;
	}
	fprintf(csv, "t_s,adc,f_cons_hz,f_mes_hz,period_ns,n,u0_ns,p_ns,i_ns,d_ns,duty_ns,retard_us\n");
	for (int k = 0; k < atomic_load(&n_log); k++) {
		struct sample *s = &log_buf[k];

		fprintf(csv, "%.3f,%d,%.2f,%.2f,%u,%u,%.0f,%.0f,%.0f,%.0f,%d,%d\n",
			s->t_s, s->adc, s->f_c, s->f_m, s->period_ns, s->n,
			s->u0, s->p, s->i, s->d, s->duty, s->late_us);
	}
	fclose(csv);
	printf("\nArret : PWM coupee. %d mesures dans %s, retard max de la boucle %d us.\n",
	       atomic_load(&n_log), csv_name, atomic_load(&g_late_max));
	return 0;
}
