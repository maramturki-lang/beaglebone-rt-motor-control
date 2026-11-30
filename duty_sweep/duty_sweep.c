/*
 * duty_sweep.c
 *
 * BeagleBone Black - test du module noyau pwm_duty
 *
 *   PWM EHRPWM1A (P9_14) --fil--> P9_11 --> module pwm_duty --> /proc/pwm_duty
 *
 * Le rapport cyclique n'est plus donne par un potentiometre : il monte
 * de 10 % a 100 % par pas fixes (consigne). A chaque pas, on lit N fois
 * la mesure du module et on calcule l'erreur consigne - mesure.
 *
 * Resultats : tableau a l'ecran + toutes les mesures dans duty_sweep.csv
 *
 * Usage : sudo ./duty_sweep [pas_%] [periode_us] [n_mesures]
 *         defaut : pas 10 %, periode 10000 us (100 Hz), 20 mesures par pas
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

#define PWM_DIR    "/sys/class/pwm/pwmchip0/pwm0"   /* EHRPWM1A = P9_14 */
#define PROC_FILE  "/proc/pwm_duty"
#define CSV_FILE   "duty_sweep.csv"
#define DUTY_MIN   10                               /* % (tableau)      */
#define DUTY_MAX   100
#define SETTLE_US  200000      /* attente apres changement de consigne   */
#define SAMPLE_US  50000       /* ecart entre deux lectures de /proc     */

static volatile sig_atomic_t stop_req;
static struct timespec t0;              /* debut du balayage */

/* temps ecoule depuis le debut du balayage (s) */
static double elapsed_s(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
}

static void on_signal(int sig)
{
	(void)sig;
	stop_req = 1;
}

/* Ecrit une valeur dans PWM_DIR/<name> */
static int pwm_write(const char *name, long value)
{
	char path[128], buf[32];
	int fd, n;

	snprintf(path, sizeof(path), "%s/%s", PWM_DIR, name);
	fd = open(path, O_WRONLY);
	if (fd < 0) {
		fprintf(stderr, "%s : %s\n", path, strerror(errno));
		return -1;
	}
	n = snprintf(buf, sizeof(buf), "%ld", value);
	if (write(fd, buf, n) < 0) {
		fprintf(stderr, "ecriture %s=%ld : %s\n", path, value, strerror(errno));
		close(fd);
		return -1;
	}
	close(fd);
	return 0;
}

/* Lit une ligne de /proc/pwm_duty.
 * Retourne 0 si OK, *constant = 1 si le module signale "(signal constant)" */
static int read_module(unsigned long long *T, unsigned long long *H,
		       double *duty, int *constant)
{
	char buf[160];
	FILE *f = fopen(PROC_FILE, "r");

	if (!f) {
		fprintf(stderr, "%s : %s (module pwm_duty charge ?)\n",
			PROC_FILE, strerror(errno));
		return -1;
	}
	if (!fgets(buf, sizeof(buf), f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	if (sscanf(buf, "period_ns=%llu high_ns=%llu duty=%lf", T, H, duty) != 3)
		return -1;
	*constant = strstr(buf, "constant") != NULL;
	return 0;
}

int main(int argc, char **argv)
{
	int step = argc > 1 ? atoi(argv[1]) : 10;
	long period_us = argc > 2 ? atol(argv[2]) : 10000;
	int nmes = argc > 3 ? atoi(argv[3]) : 20;
	long period_ns = period_us * 1000;
	FILE *csv;

	if (step < 1 || step > 90 || period_us < 100 || period_us > 1000000 ||
	    nmes < 1 || nmes > 1000) {
		fprintf(stderr, "usage : %s [pas_%% 1..90] [periode_us 100..1000000] "
			"[n_mesures 1..1000]\n", argv[0]);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	csv = fopen(CSV_FILE, "w");
	if (!csv) {
		perror(CSV_FILE);
		return 1;
	}
	fprintf(csv, "consigne_pct,mesure_pct,erreur_pct,period_ns,high_ns,"
		"erreur_period_ns,constant,temps_s\n");

	/* duty a 0 avant de changer la periode (duty <= periode toujours) */
	if (pwm_write("duty_cycle", 0) < 0 || pwm_write("period", period_ns) < 0 ||
	    pwm_write("enable", 1) < 0)
		return 1;
	clock_gettime(CLOCK_MONOTONIC, &t0);

	printf("PWM %ld us (%.1f Hz), pas %d %%, %d mesures par pas. Ctrl-C pour arreter.\n",
	       period_us, 1e6 / period_us, step, nmes);
	printf("--------------------------------------------------------------------------\n");
	printf("consigne | mesure moy | err moy | err min | err max | err periode moy\n");
	printf("   (%%)   |    (%%)     | (pts %%) | (pts %%) | (pts %%) |      (us)\n");
	printf("--------------------------------------------------------------------------\n");

	for (int c = DUTY_MIN; c <= DUTY_MAX && !stop_req; c += step) {
		long duty_ns = period_ns * c / 100;
		double sum = 0, emin = 1e9, emax = -1e9, sum_dT = 0;
		int ok = 0;

		if (pwm_write("duty_cycle", duty_ns) < 0)
			break;
		usleep(SETTLE_US);   /* laisse passer plusieurs periodes */

		for (int i = 0; i < nmes && !stop_req; i++) {
			unsigned long long T, H;
			double m;
			int cst;

			if (read_module(&T, &H, &m, &cst) == 0) {
				/* consigne exacte = duty_ns / period_ns */
				double cons = 100.0 * duty_ns / period_ns;
				double e = m - cons;
				double dT = (double)T - period_ns;

				sum += m;
				sum_dT += dT;
				if (e < emin)
					emin = e;
				if (e > emax)
					emax = e;
				ok++;
				fprintf(csv, "%.2f,%.2f,%.2f,%llu,%llu,%.0f,%d,%.3f\n",
					cons, m, e, T, H, dT, cst, elapsed_s());
			}
			usleep(SAMPLE_US);
		}
		if (!ok) {
			fprintf(stderr, "aucune mesure lue a %d %%\n", c);
			break;
		}
		printf("  %5.1f  |   %6.2f   | %+6.2f  | %+6.2f  | %+6.2f  |   %+8.1f\n",
		       100.0 * duty_ns / period_ns, sum / ok,
		       sum / ok - 100.0 * duty_ns / period_ns, emin, emax,
		       sum_dT / ok / 1000.0);
		fflush(stdout);
		fflush(csv);
	}

	/* arret propre */
	pwm_write("duty_cycle", 0);
	pwm_write("enable", 0);
	fclose(csv);
	printf("--------------------------------------------------------------------------\n");
	printf("PWM coupee. Toutes les mesures sont dans %s\n", CSV_FILE);
	return 0;
}
