#!/usr/bin/env python3
"""hist_stats.py - statistiques des histogrammes cyclictest (--histfile)

Usage (sur le PC, dans ~/beaglebone-rt-motor-control/benchmark_rt) :
    python3 pc/hist_stats.py results/*.hist

Affiche un tableau (nb mesures, min, moyenne, P50, P99, P99.9, P99.99, max,
overflows) puis l'apport du noyau RT (rapport std / rt) pour chaque
configuration presente sur les deux noyaux. Ecrit aussi results/stats.csv.

Format lu (fichier ecrit par cyclictest -h N --histfile=F, 1 thread) :
    000000 000000        <- latence en us, nombre de mesures
    ...
    # Min Latencies: 00012
    # Avg Latencies: 00025
    # Max Latencies: 00085
    # Histogram Overflows: 00000
"""
import csv
import math
import os
import re
import sys

PCTS = (50, 99, 99.9, 99.99)
META_RE = re.compile(r'#\s*(Total|Min Latencies|Avg Latencies|Max Latencies|'
                     r'Histogram Overflows):\s*(\d+)')


def load(path):
    hist, meta = {}, {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if line.startswith('#'):
                m = META_RE.match(line)
                if m:
                    meta[m.group(1)] = int(m.group(2))
                continue
            parts = line.split()
            if len(parts) >= 2 and parts[0].isdigit() and parts[1].isdigit():
                us = int(parts[0])
                hist[us] = hist.get(us, 0) + int(parts[1])
    return hist, meta


def percentile(hist, overflows, p):
    """Plus petite latence L telle que p % des mesures sont <= L.
    None si elle tombe dans les overflows (au-dela de l'histogramme)."""
    total = sum(hist.values()) + overflows
    target = math.ceil(total * p / 100.0)
    acc = 0
    for us in sorted(hist):
        acc += hist[us]
        if acc >= target:
            return us
    return None


def stats(path):
    hist, meta = load(path)
    ovf = meta.get('Histogram Overflows', 0)
    n_in = sum(hist.values())
    if n_in + ovf == 0:
        raise ValueError('aucune mesure')
    nonzero = [us for us, c in hist.items() if c]
    hist_max = max(hist) if hist else 0
    s = {
        'essai': os.path.splitext(os.path.basename(path))[0],
        'n': n_in + ovf,
        'min': meta.get('Min Latencies', min(nonzero) if nonzero else None),
        # moyenne exacte calculee par cyclictest ; sinon moyenne de l'histogramme
        'moy': meta.get('Avg Latencies',
                        round(sum(us * c for us, c in hist.items()) / n_in) if n_in else None),
        'max': meta.get('Max Latencies', max(nonzero) if nonzero else None),
        'overflows': ovf,
        'hist_max': hist_max,
    }
    for p in PCTS:
        s['P%g' % p] = percentile(hist, ovf, p)
    return s


def write_logbin(path, hist, nb=20):
    """Histogramme regroupe en classes logarithmiques (nb par decade) pour
    plot_synthese.gp. Colonnes : debut_us fin_us densite (reveils par us).
    Densite = mesures de la classe / nombre de valeurs entieres (us) qu'elle
    contient : sinon les classes de 1 us et de 2 us alterneraient en dents de
    scie. Classes vides ecrites 0 (la courbe redescend a l'axe)."""
    used = [us for us, c in hist.items() if c and us > 0]
    if not used:
        return
    first = max(int(math.floor(math.log10(min(used)) * nb)) - 1, 0)
    last = int(math.floor(math.log10(max(used)) * nb)) + 1
    with open(path, 'w') as f:
        f.write('# debut_us fin_us densite_reveils_par_us\n')
        for i in range(first, last + 1):
            lo, hi = 10 ** (i / nb), 10 ** ((i + 1) / nb)
            # limitee a la fin de l'histogramme (au-dela : overflows)
            ints = range(math.ceil(lo), min(math.ceil(hi), max(hist) + 1))
            if len(ints) == 0:
                continue          # classe sans valeur entiere : sautee
            n = sum(hist.get(us, 0) for us in ints)
            f.write('%.4f %.4f %.6g\n' % (lo, hi, n / len(ints)))
        f.write('%.4f %.4f 0\n' % (10 ** ((last + 1) / nb), 10 ** ((last + 2) / nb)))


def fmt(v, hist_max):
    return '>%d' % hist_max if v is None else str(v)


def main(files):
    if not files:
        print(__doc__)
        return 1
    rows = []
    for path in files:
        try:
            rows.append(stats(path))
            write_logbin(os.path.splitext(path)[0] + '.logbin', load(path)[0])
        except (OSError, ValueError) as e:
            print('IGNORE %s : %s' % (path, e), file=sys.stderr)
    if not rows:
        return 1

    cols = ['essai', 'n', 'min', 'moy'] + ['P%g' % p for p in PCTS] + ['max', 'overflows']
    print('Latences cyclictest en microsecondes')
    print('| ' + ' | '.join(cols) + ' |')
    print('|' + '---|' * len(cols))
    for r in rows:
        print('| ' + ' | '.join(fmt(r[c], r['hist_max']) if c.startswith('P') else str(r[c])
                                for c in cols) + ' |')

    # apport du noyau RT : meme politique, meme charge, std contre rt
    by_name = {r['essai']: r for r in rows}
    pairs = []
    for name, r in sorted(by_name.items()):
        if name.startswith('std_') and 'rt_' + name[4:] in by_name:
            pairs.append((name[4:], r, by_name['rt_' + name[4:]]))
    if pairs:
        print()
        print('Apport du noyau PREEMPT_RT (valeur noyau standard / valeur noyau RT)')
        print('| configuration | max std | max rt | rapport max | P99.99 std | P99.99 rt |')
        print('|---|---|---|---|---|---|')
        for conf, s, r in pairs:
            ratio = '%.1f' % (s['max'] / r['max']) if r['max'] else 'n/a'
            print('| %s | %s | %s | %s | %s | %s |' % (
                conf, s['max'], r['max'], ratio,
                fmt(s['P99.99'], s['hist_max']), fmt(r['P99.99'], r['hist_max'])))
        # meme comparaison en numerique pour plot_comparaison.gp
        cmp_dat = os.path.join(os.path.dirname(os.path.abspath(files[0])), 'comparaison.dat')
        with open(cmp_dat, 'w') as f:
            f.write('# configuration max_std max_rt\n')
            for conf, s, r in pairs:
                f.write('%s %d %d\n' % (conf, s['max'], r['max']))

    out = os.path.join(os.path.dirname(os.path.abspath(files[0])), 'stats.csv')
    with open(out, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(cols)
        for r in rows:
            w.writerow([fmt(r[c], r['hist_max']) if c.startswith('P') else r[c] for c in cols])
    # meme tableau en numerique pour gnuplot (plot_synthese.gp) :
    # un percentile au-dela de l'histogramme est ecrit hist_max + 1
    dat = os.path.join(os.path.dirname(out), 'stats_plot.dat')
    with open(dat, 'w') as f:
        f.write('# essai min moy P50 P99 P99.9 P99.99 max overflows hist_max\n')
        for r in rows:
            vals = [r['min'], r['moy']] + \
                   [r[c] if r[c] is not None else r['hist_max'] + 1
                    for c in ('P50', 'P99', 'P99.9', 'P99.99')] + \
                   [r['max'], r['overflows'], r['hist_max']]
            f.write(r['essai'] + ' ' + ' '.join(str(v) for v in vals) + '\n')
    print()
    print('Tableau ecrit dans %s (et %s pour gnuplot)' % (out, dat))
    for r in rows:
        if r['overflows']:
            print('ATTENTION %s : %d mesures au-dela de %d us (overflows) ; '
                  'le max reste exact, les percentiles marques ">" sont des bornes.'
                  % (r['essai'], r['overflows'], r['hist_max']))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
