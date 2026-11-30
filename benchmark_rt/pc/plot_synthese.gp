# plot_synthese.gp - figure de synthese des essais cyclictest d'UN noyau
#
#   a) gauche : histogrammes des latences (echelles log), 4 configurations
#   b) droite : mediane, P99.99 et max de chaque configuration
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/benchmark_rt) :
#   python3 pc/hist_stats.py results/rt_fifo_idle.hist results/rt_fifo_stress.hist \
#                            results/rt_other_idle.hist results/rt_other_stress.hist
#   gnuplot -e "k='rt'" pc/plot_synthese.gp        -> plots/synthese_rt.png
#   (k='std' pour le noyau standard, apres avoir relance hist_stats.py sur les std_*)
#
# Couleur = politique (bleu SCHED_FIFO, orange SCHED_OTHER) ;
# trait plein = sous charge, pointilles = au repos.

if (!exists("k")) k = 'rt'
if (!exists("ktitle")) ktitle = (k eq 'rt' ? 'noyau PREEMPT\_RT 6.12.111-bone-rt-r73' : 'noyau standard 6.12.111-bone73')
if (!exists("headline")) headline = (k eq 'rt' ? \
    'Sur le noyau PREEMPT\_RT, seul SCHED\_FIFO garde une latence bornée : 102 µs au pire sous charge, contre 74 ms en SCHED\_OTHER' : \
    'Sur le noyau standard, même SCHED\_FIFO monte à 1,5 ms sous charge ; SCHED\_OTHER atteint 239 ms')
# annotation des reveils hors histogramme (> 20 ms) de l'essai other/stress
if (!exists("ovf1")) ovf1 = (k eq 'rt' ? '720 réveils > 20 ms' : '38 587 réveils > 20 ms (13 %)')
if (!exists("ovf2")) ovf2 = (k eq 'rt' ? '(hors axe, max 74 ms)' : '(hors axe, max 239 ms)')
out = sprintf('plots/synthese_%s.png', k)
dat = 'results/stats_plot.dat'
f_fi = sprintf('results/%s_fifo_idle.hist', k)
f_fs = sprintf('results/%s_fifo_stress.hist', k)
f_oi = sprintf('results/%s_other_idle.hist', k)
f_os = sprintf('results/%s_other_stress.hist', k)

# ---- palette (emplacements 1 et 2 de la palette de reference) et encre ----
C_FIFO  = '#2a78d6'
C_OTHER = '#eb6834'
INK     = '#1f1f1d'
INK2    = '#52514e'
GRID    = '#e3e2dd'

system('mkdir -p plots')
set encoding utf8
set terminal pngcairo size 1600,820 enhanced font 'Sans,13' background '#ffffff'
set output out
set datafile commentschars '#'
set border 3 lc rgb INK2 lw 1
set tics nomirror textcolor rgb INK2
set grid xtics ytics lc rgb GRID lw 1 dt 1
set style line 1 lc rgb C_FIFO  lw 2.5 dt 1
set style line 2 lc rgb C_FIFO  lw 2.5 dt (6,4)
set style line 3 lc rgb C_OTHER lw 2.5 dt 1
set style line 4 lc rgb C_OTHER lw 2.5 dt (6,4)

set multiplot
set label 100 headline at screen 0.035, 0.955 left font 'Sans,17' textcolor rgb INK
set label 101 sprintf('cyclictest : 300 000 réveils de 1 ms par essai (5 min) - %s - BeagleBone Black, gouverneur performance', ktitle) \
    at screen 0.035, 0.912 left font 'Sans,12' textcolor rgb INK2

# =================== a) histogrammes ===================
set lmargin at screen 0.075
set rmargin at screen 0.545
set tmargin at screen 0.82
set bmargin at screen 0.13
set label 1 'a) Distribution des latences  {/=11 (20 classes logarithmiques par décade)}' at screen 0.075, 0.855 left font 'Sans,14' textcolor rgb INK
set logscale xy
set xrange [5:40000]
set yrange [0.0005:600000]
set xtics ('10 µs' 10, '100 µs' 100, '1 ms' 1000, '10 ms' 10000)
set mxtics 10
set ytics ('0,001' 0.001, '0,01' 0.01, '0,1' 0.1, '1' 1, '10' 10, '100' 100, '1 000' 1000, '10 000' 10000, '100 000' 100000)
set xlabel 'Latence de réveil (échelle log)' textcolor rgb INK2
set ylabel 'Réveils par µs (densité, échelle log)' textcolor rgb INK2 offset 1,0
set key at graph 0.98, 0.97 right top Left reverse samplen 3 spacing 1.3 \
    box lc rgb GRID opaque textcolor rgb INK font 'Sans,12'
# periode de reveil : au-dela, le reveil a rate une periode entiere
set arrow 1 from 1000, 0.0005 to 1000, 600000 nohead lc rgb INK2 dt (2,4) lw 1 back
set label 2 'période = 1 ms' at 880, 300000 right font 'Sans,11' textcolor rgb INK2
set label 3 'SCHED\_OTHER - charge : '.ovf1 at graph 0.98, 0.70 right font 'Sans,11' textcolor rgb C_OTHER
set label 4 ovf2 at graph 0.98, 0.655 right font 'Sans,11' textcolor rgb C_OTHER

# fichiers .logbin ecrits par hist_stats.py : classes logarithmiques
# (20 par decade), densite = reveils par us. Une classe vide (0) est sous
# l'axe : la courbe redescend jusqu'en bas.
b_fi = sprintf('results/%s_fifo_idle.logbin', k)
b_fs = sprintf('results/%s_fifo_stress.logbin', k)
b_oi = sprintf('results/%s_other_idle.logbin', k)
b_os = sprintf('results/%s_other_stress.logbin', k)
y0(d) = (d > 0 ? d : 1e-6)
plot b_fi using 1:(y0($3)) with steps ls 2 title 'SCHED\_FIFO 80 - repos', \
     b_fs using 1:(y0($3)) with steps ls 1 title 'SCHED\_FIFO 80 - charge', \
     b_oi using 1:(y0($3)) with steps ls 4 title 'SCHED\_OTHER - repos', \
     b_os using 1:(y0($3)) with steps ls 3 title 'SCHED\_OTHER - charge'

unset label 1; unset label 2; unset label 3; unset label 4; unset arrow 1
unset key

# =================== b) pire cas ===================
set lmargin at screen 0.735
set rmargin at screen 0.975
set label 1 'b) Médiane, P99,99 et maximum' at screen 0.60, 0.855 left font 'Sans,14' textcolor rgb INK
unset logscale y
set logscale x
set xrange [5:2000000]
set xtics ('10 µs' 10, '1 ms' 1000, '100 ms' 100000, '1 s' 1000000)
set xtics add ('' 100 1, '' 10000 1)
set yrange [0.4:4.9]
unset mytics
set ytics ('SCHED\_FIFO 80 - repos' 4, 'SCHED\_FIFO 80 - charge' 3, \
           'SCHED\_OTHER - repos' 2, 'SCHED\_OTHER - charge' 1) textcolor rgb INK font 'Sans,12'
set grid noytics xtics
set xlabel 'Latence de réveil (échelle log)' textcolor rgb INK2
unset ylabel
set arrow 1 from 1000, 0.4 to 1000, 4.9 nohead lc rgb INK2 dt (2,4) lw 1 back

row(s) = (s eq k.'_fifo_idle' ? 4 : s eq k.'_fifo_stress' ? 3 : s eq k.'_other_idle' ? 2 : s eq k.'_other_stress' ? 1 : 1/0)
col(s) = (strstrt(s, 'fifo') > 0 ? 0x2a78d6 : 0xeb6834)
fmtus(v) = (v >= 1000 ? sprintf('%.1f ms', v / 1000.0) : sprintf('%d µs', v))
# colonnes de stats_plot.dat : 1 essai 2 min 3 moy 4 P50 5 P99 6 P99.9 7 P99.99 8 max 9 overflows 10 hist_max
ovf(c) = (column(c) > column(10))

set key at graph 1.0, 1.0 right top horizontal samplen 1 spacing 1 width 1 \
    nobox textcolor rgb INK2 font 'Sans,11'
plot dat using 2:(row(strcol(1))):($8 - $2):(0) with vectors nohead lw 6 lc rgb '#d9d8d3' notitle, \
     dat using 8:(row(strcol(1))):(col(strcol(1))) with points pt 5 ps 1.8 lc rgb variable notitle, \
     dat using (ovf(7) ? 1/0 : $7):(row(strcol(1))):(col(strcol(1))) with points pt 13 ps 2.2 lc rgb variable notitle, \
     dat using (ovf(7) ? $10 : 1/0):(row(strcol(1))):(col(strcol(1))) with points pt 12 ps 2.2 lw 2 lc rgb variable notitle, \
     dat using 4:(row(strcol(1))):(col(strcol(1))) with points pt 7 ps 2.0 lc rgb variable notitle, \
     dat using 8:(row(strcol(1))):(fmtus($8)) with labels left offset 1.3,0 font 'Sans,12' textcolor rgb INK notitle, \
     dat using (ovf(7) ? $10 : 1/0):(row(strcol(1))):('P99,99 > 20 ms') with labels center offset 0,-1.3 font 'Sans,10' textcolor rgb INK2 notitle, \
     NaN with points pt 7 ps 1.6 lc rgb INK2 title 'médiane', \
     NaN with points pt 13 ps 1.8 lc rgb INK2 title 'P99,99', \
     NaN with points pt 5 ps 1.5 lc rgb INK2 title 'max'

unset multiplot
set output
print 'Image ecrite : ', out
