# plot_charge.gp - regulation PI sous charge (hackbench) : temps reel vs non temps reel
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/regul_pid) :  gnuplot plot_charge.gp
# Colonnes : 1 t_s 3 f_cons_hz 4 f_mes_hz 11 duty_ns 12 retard_us

if (!exists("fRT")) fRT = 'data/charge_rt.csv'
if (!exists("fNR")) fNR = 'data/charge_nonrt.csv'
if (!exists("out")) out = 'plots/charge_rt_vs_nonrt.png'

set encoding utf8
set datafile separator ','
system('mkdir -p plots')
set terminal pngcairo size 1200,820 enhanced font 'Sans,11' background '#ffffff'
set output out
set grid lc rgb '#e3e2dd'
set border 3 lc rgb '#52514e'
set tics nomirror
set key top right box opaque noenhanced
C_RT = '#2a78d6'
C_NR = '#eb6834'

set multiplot layout 2,1 title 'PI sous charge (hackbench) : boucle SCHED\_FIFO 80 vs boucle normale (SCHED\_OTHER), consigne 40 Hz' font 'Sans,14'

set title 'Vitesse mesurée'
set ylabel 'Vitesse (impulsions/s)'
set xrange [0:21]
set yrange [0:*]
plot fNR using 1:4 with lines lw 1.5 lc rgb C_NR title 'non temps réel', \
     fRT using 1:4 with lines lw 2 lc rgb C_RT title 'temps réel', \
     fRT using 1:3 with steps lw 1.5 dt (6,4) lc rgb '#52514e' title 'consigne'

set title 'Retard de réveil de la boucle (échelle log) : la boucle doit tourner toutes les 100 ms'
set ylabel 'Retard (µs)'
set xlabel 'Temps (s)'
set logscale y
set yrange [10:1e6]
set ytics ('10 µs' 10, '100 µs' 100, '1 ms' 1000, '10 ms' 10000, '100 ms' 100000, '1 s' 1000000)
plot fNR using 1:($12 > 0 ? $12 : 1/0) with points pt 7 ps 0.6 lc rgb C_NR title 'non temps réel', \
     fRT using 1:($12 > 0 ? $12 : 1/0) with points pt 7 ps 0.6 lc rgb C_RT title 'temps réel'

unset multiplot
set output
print 'Image ecrite : ', out
