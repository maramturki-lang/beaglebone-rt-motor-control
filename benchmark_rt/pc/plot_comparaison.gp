# plot_comparaison.gp - noyau standard vs PREEMPT_RT (cyclictest)
#
#   a) gauche : densite des latences sous charge, les deux noyaux
#   b) droite : latence maximale de chaque configuration, standard -> RT
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/benchmark_rt) :
#   python3 pc/hist_stats.py results/rt_*_idle.hist results/rt_*_stress.hist \
#                            results/std_*_idle.hist results/std_*_stress.hist
#   gnuplot pc/plot_comparaison.gp            -> plots/comparaison_std_rt.png
#
# Couleur = noyau (gris : standard, bleu : PREEMPT_RT) ;
# trait plein = SCHED_FIFO 80, pointilles = SCHED_OTHER.

set encoding utf8
C_STD = '#8a8984'
C_RT  = '#2a78d6'
INK   = '#1f1f1d'
INK2  = '#52514e'
GRID  = '#e3e2dd'

system('mkdir -p plots')
set terminal pngcairo size 1600,820 enhanced font 'Sans,13' background '#ffffff'
set output 'plots/comparaison_std_rt.png'
set datafile commentschars '#'
set border 3 lc rgb INK2 lw 1
set tics nomirror textcolor rgb INK2
set grid xtics ytics lc rgb GRID lw 1

set multiplot
set label 100 'Sous charge, PREEMPT\_RT + SCHED\_FIFO divise la pire latence par 15 : 1 519 µs (noyau standard) → 102 µs' \
    at screen 0.035, 0.955 left font 'Sans,17' textcolor rgb INK
set label 101 'cyclictest, 300 000 réveils de 1 ms par essai, BeagleBone Black ; noyaux 6.12.111-bone73 (standard) et 6.12.111-bone-rt-r73 (PREEMPT\_RT)' \
    at screen 0.035, 0.912 left font 'Sans,12' textcolor rgb INK2

# =================== a) densites sous charge ===================
set lmargin at screen 0.075
set rmargin at screen 0.545
set tmargin at screen 0.82
set bmargin at screen 0.13
set label 1 'a) Distribution des latences sous charge  {/=11 (20 classes log par décade)}' at screen 0.075, 0.855 left font 'Sans,14' textcolor rgb INK
set logscale xy
set xrange [5:40000]
set yrange [0.0005:600000]
set xtics ('10 µs' 10, '100 µs' 100, '1 ms' 1000, '10 ms' 10000)
set mxtics 10
set ytics ('0,001' 0.001, '0,01' 0.01, '0,1' 0.1, '1' 1, '10' 10, '100' 100, '1 000' 1000, '10 000' 10000, '100 000' 100000)
set xlabel 'Latence de réveil (échelle log)' textcolor rgb INK2
set ylabel 'Réveils par µs (densité, échelle log)' textcolor rgb INK2 offset 1,0
set key at graph 0.98, 0.97 right top Left reverse samplen 3 spacing 1.3 width -2 \
    box lc rgb GRID opaque textcolor rgb INK font 'Sans,12'
set arrow 1 from 1000, 0.0005 to 1000, 600000 nohead lc rgb INK2 dt (2,4) lw 1 back
set label 2 'période = 1 ms' at 880, 300000 right font 'Sans,11' textcolor rgb INK2

y0(d) = (d > 0 ? d : 1e-6)
plot 'results/std_other_stress.logbin' using 1:(y0($3)) with steps lc rgb C_STD lw 2.5 dt (6,4) title 'standard - SCHED\_OTHER', \
     'results/rt_other_stress.logbin'  using 1:(y0($3)) with steps lc rgb C_RT  lw 2.5 dt (6,4) title 'PREEMPT\_RT - SCHED\_OTHER', \
     'results/std_fifo_stress.logbin'  using 1:(y0($3)) with steps lc rgb C_STD lw 2.5 title 'standard - SCHED\_FIFO 80', \
     'results/rt_fifo_stress.logbin'   using 1:(y0($3)) with steps lc rgb C_RT  lw 2.5 title 'PREEMPT\_RT - SCHED\_FIFO 80'

unset label 1; unset label 2; unset arrow 1; unset key

# =================== b) latence maximale ===================
set lmargin at screen 0.735
set rmargin at screen 0.975
set label 1 'b) Latence maximale : standard → PREEMPT\_RT' at screen 0.60, 0.855 left font 'Sans,14' textcolor rgb INK
unset logscale y
set logscale x
set xrange [3:2000000]
set xtics ('10 µs' 10, '1 ms' 1000, '100 ms' 100000, '1 s' 1000000)
set xtics add ('' 100 1, '' 10000 1)
set yrange [0.4:4.9]
set ytics ('SCHED\_FIFO 80 - repos' 4, 'SCHED\_FIFO 80 - charge' 3, \
           'SCHED\_OTHER - repos' 2, 'SCHED\_OTHER - charge' 1) textcolor rgb INK font 'Sans,12'
set grid noytics xtics
set xlabel 'Latence maximale (échelle log)' textcolor rgb INK2
unset ylabel
set arrow 1 from 1000, 0.4 to 1000, 4.9 nohead lc rgb INK2 dt (2,4) lw 1 back

row(s) = (s eq 'fifo_idle' ? 4 : s eq 'fifo_stress' ? 3 : s eq 'other_idle' ? 2 : s eq 'other_stress' ? 1 : 1/0)
fmtus(v) = (v >= 1000 ? sprintf('%.1f ms', v / 1000.0) : sprintf('%d µs', v))
ratio(a, b) = (a >= b ? sprintf('÷ %.1f', a / b) : sprintf('× %.1f', b / a))
lo(a, b) = (a < b ? a : b)
hi(a, b) = (a > b ? a : b)
dat = 'results/comparaison.dat'

set key at graph 1.0, 1.0 right top horizontal samplen 1 spacing 1 width 1 nobox textcolor rgb INK2 font 'Sans,11'
plot dat using 2:(row(strcol(1))):($3 - $2):(0) with vectors head size 0.12,25 filled lw 2 lc rgb '#c9c8c2' notitle, \
     dat using 2:(row(strcol(1))) with points pt 5 ps 1.9 lc rgb C_STD notitle, \
     dat using 3:(row(strcol(1))) with points pt 5 ps 1.9 lc rgb C_RT notitle, \
     dat using (lo($2,$3)):(row(strcol(1))):(fmtus(lo($2,$3))) with labels right offset -1.2,0 font 'Sans,11' textcolor rgb INK notitle, \
     dat using (hi($2,$3)):(row(strcol(1))):(fmtus(hi($2,$3))) with labels left offset 1.2,0 font 'Sans,11' textcolor rgb INK notitle, \
     dat using (sqrt($2*$3)):(row(strcol(1))):(ratio($2,$3)) with labels center offset 0,1.1 font 'Sans,11' textcolor rgb INK2 notitle, \
     NaN with points pt 5 ps 1.5 lc rgb C_STD title 'standard', \
     NaN with points pt 5 ps 1.5 lc rgb C_RT title 'PREEMPT\_RT'

unset multiplot
set output
print 'Image ecrite : plots/comparaison_std_rt.png'
