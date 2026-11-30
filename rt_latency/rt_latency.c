/*
 * rt_latency.c - mini "cyclictest" : mesure la latence de reveil d'un thread
 * periodique (clock_nanosleep en temps absolu) et affiche min/moy/max,
 * percentiles et histogramme resume.
 *
 * Latence = (heure reelle du reveil) - (heure de reveil prevue).
 *
 * Usage : sudo ./rt_latency [-p prio] [-i intervalle_us] [-d duree_s]
 *   -p  priorite SCHED_FIFO (1..99), 0 = ordonnancement normal (defaut 80)
 *   -i  periode en microsecondes (defaut 1000 = 1 ms)
 *   -d  duree en secondes (defaut 30)
 * Ctrl-C arrete la mesure et affiche quand meme le resultat.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define HIST_MAX 2000                   /* cases de 1 us ; derniere = debordement */

static volatile sig_atomic_t stop_req;
static unsigned long hist[HIST_MAX + 1];

static void on_signal(int sig)
{
	(void)sig;
	stop_req = 1;
}

static int64_t to_ns(const struct timespec *t)
{
	return (int64_t)t->tv_sec * 1000000000LL + t->tv_nsec;
}

static void add_ns(struct timespec *t, long ns)
{
	t->tv_nsec += ns;
	while (t->tv_nsec >= 1000000000L) {
		t->tv_nsec -= 1000000000L;
		t->tv_sec++;
	}
}

/* plus petite latence (us) telle qu'au moins pct % des echantillons sont <= */
static long percentile(unsigned long total, double pct)
{
	unsigned long need = (unsigned long)(total * pct / 100.0), acc = 0;

	if (need < 1)
		need = 1;
	for (long i = 0; i <= HIST_MAX; i++) {
		acc += hist[i];
		if (acc >= need)
			return i;
	}
	return HIST_MAX;
}

int main(int argc, char **argv)
{
	int prio = 80, interval_us = 1000, duration_s = 30;
	int opt;

	while ((opt = getopt(argc, argv, "p:i:d:")) != -1) {
		switch (opt) {
		case 'p': prio = atoi(optarg); break;
		case 'i': interval_us = atoi(optarg); break;
		case 'd': duration_s = atoi(optarg); break;
		default:
			fprintf(stderr, "usage: %s [-p prio] [-i intervalle_us] [-d duree_s]\n",
				argv[0]);
			return 1;
		}
	}
	if (prio < 0 || prio > 99 || interval_us < 100 || duration_s < 1) {
		fprintf(stderr, "parametres invalides (prio 0..99, intervalle >= 100 us, duree >= 1 s)\n");
		return 1;
	}

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
		perror("mlockall (on continue)");

	if (prio > 0) {
		struct sched_param sp = { .sched_priority = prio };

		if (sched_setscheduler(0, SCHED_FIFO, &sp) < 0) {
			perror("sched_setscheduler (lance avec sudo ?)");
			return 1;
		}
	}

	const long interval_ns = interval_us * 1000L;
	const unsigned long loops = (unsigned long)duration_s * 1000000UL / interval_us;
	int64_t min_ns = INT64_MAX, max_ns = 0, sum_ns = 0;
	unsigned long n = 0, over100 = 0, over500 = 0, max_at = 0;
	struct timespec next, now;

	printf("Mesure : %s, intervalle %d us, duree %d s (%lu echantillons)\n",
	       prio > 0 ? "SCHED_FIFO" : "ordonnancement NORMAL", interval_us,
	       duration_s, loops);
	if (prio > 0)
		printf("Priorite SCHED_FIFO : %d\n", prio);
	fflush(stdout);

	clock_gettime(CLOCK_MONOTONIC, &next);
	for (n = 0; n < loops && !stop_req; n++) {
		int r;

		add_ns(&next, interval_ns);
		while ((r = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL)) == EINTR &&
		       !stop_req)
			;
		if (r != 0 && r != EINTR) {
			fprintf(stderr, "clock_nanosleep : %s\n", strerror(r));
			break;
		}
		if (stop_req)
			break;

		clock_gettime(CLOCK_MONOTONIC, &now);
		int64_t lat = to_ns(&now) - to_ns(&next);

		if (lat < 0)
			lat = 0;
		if (lat < min_ns) min_ns = lat;
		if (lat > max_ns) { max_ns = lat; max_at = n; }
		sum_ns += lat;
		long us = (long)(lat / 1000);

		if (us > 100) over100++;
		if (us > 500) over500++;
		hist[us > HIST_MAX ? HIST_MAX : us]++;
	}

	if (n == 0) {
		fprintf(stderr, "aucun echantillon\n");
		return 1;
	}

	printf("\n=== Resultat (%lu echantillons) ===\n", n);
	printf("min = %lld us   moyenne = %.1f us   MAX = %lld us (echantillon %lu)\n",
	       (long long)(min_ns / 1000), (double)sum_ns / n / 1000.0,
	       (long long)(max_ns / 1000), max_at);
	printf("percentiles : 50%% <= %ld us | 99%% <= %ld us | 99.9%% <= %ld us | 99.99%% <= %ld us\n",
	       percentile(n, 50.0), percentile(n, 99.0), percentile(n, 99.9),
	       percentile(n, 99.99));
	printf("latences > 100 us : %lu (%.3f %%)   > 500 us : %lu (%.3f %%)\n",
	       over100, 100.0 * over100 / n, over500, 100.0 * over500 / n);
	if (max_ns / 1000 >= HIST_MAX)
		printf("(attention : le max depasse %d us, il est dans la derniere case)\n", HIST_MAX);
	return 0;
}
