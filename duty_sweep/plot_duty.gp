# plot_duty.gp - courbes des balayages duty_sweep (module pwm_duty)
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/duty_sweep) :
#   gnuplot plot_duty.gp
#   gnuplot -e "fA='duty_sweep.csv'; fB='duty_sweep_prio90.csv'" plot_duty.gp
#
# Colonnes du CSV :
#   1 consigne_pct  2 mesure_pct  3 erreur_pct  4 period_ns  5 high_ns
#   6 erreur_period_ns  7 constant (1 = plus de fronts, ligne a 100 %)
#
# Mise a l'echelle : ns -> us, rapport cyclique en %, erreur en points de %.
# Images PNG ecrites dans ./plots/

if (!exists("fA")) fA = 'duty_sweep.csv'
if (!exists("fB")) fB = 'duty_sweep_prio90.csv'
if (!exists("tA")) tA = 'IRQ thread prio 50'
if (!exists("tB")) tB = 'IRQ thread prio 90'
if (!exists("T_us")) T_us = 10000.0       # periode PWM de consigne (us)

system('mkdir -p plots')
set datafile separator ','
set terminal pngcairo size 1000,650 enhanced font 'Sans,11'
set grid
set key top left box opaque noenhanced

# ligne a 100 % (constant=1) : pas de periode mesuree -> exclue
okT(c) = (c == 0)

# ---------- 1. mesure en fonction de la consigne ----------
set output 'plots/1_mesure_vs_consigne.png'
set title 'Rapport cyclique mesure par le module en fonction de la consigne (PWM 100 Hz)'
set xlabel 'Consigne (%)'
set ylabel 'Mesure /proc/pwm\_duty (%)'
set xrange [0:105]
set yrange [0:105]
set xtics 10
set ytics 10
plot x title 'ideal (mesure = consigne)' with lines lw 2 lc rgb 'gray50', \
     fA using 1:2 title tA with points pt 7 ps 0.8 lc rgb '#d62728', \
     fB using ($1+1):2 title tB.' (decale +1 % pour lisibilite)' with points pt 5 ps 0.8 lc rgb '#1f77b4'

# ---------- 2. erreur sur le rapport cyclique ----------
set output 'plots/2_erreur_duty.png'
set title 'Erreur sur le rapport cyclique : mesure - consigne'
set xlabel 'Consigne (%)'
set ylabel 'Erreur (points de %)'
set xrange [5:105]
set autoscale y
set ytics autofreq
set offsets 0, 0, 0.5, 0.5
plot 0 notitle with lines lw 1 lc rgb 'black', \
     fA using 1:3 title tA with points pt 7 ps 0.8 lc rgb '#d62728', \
     fB using ($1+1):3 title tB.' (decale +1 %)' with points pt 5 ps 0.8 lc rgb '#1f77b4'
set offsets 0, 0, 0, 0

# ---------- 3. erreurs en fonction du temps ----------
# Colonne 8 (temps_s) ecrite par duty_sweep depuis la version horodatee.
# Anciens CSV sans colonne 8 : temps reconstruit a partir du rythme du
# programme (200 ms d'attente puis 20 lectures espacees de 50 ms par pas),
# donc approximatif (les ms d'ecriture/lecture sysfs ne sont pas comptees).
settle = 0.2
dt     = 0.05
nper   = 20
t_est(i) = int(i / nper) * (settle + nper * dt) + settle + (int(i) % nper) * dt
t_of(i)  = valid(8) ? $8 : t_est(i)

set output 'plots/3_erreurs_vs_temps.png'
set terminal pngcairo size 1100,950 enhanced font 'Sans,11'
set multiplot layout 3,1 title 'Balayage 10 % -> 100 % : consigne et erreurs en fonction du temps (PWM 100 Hz)'
set key top left box opaque noenhanced
set xlabel ''
set autoscale x
set xtics 1
set format x ''

# (a) consigne
set title 'Consigne de rapport cyclique'
set ylabel 'Consigne (%)'
set yrange [0:105]
set ytics 20
unset key
plot fA using (t_of($0)):1 notitle with steps lw 2 lc rgb 'gray30'
set key top left box opaque noenhanced

# (b) erreur sur le rapport cyclique
set title 'Erreur sur le rapport cyclique (mesure - consigne)'
set ylabel 'Erreur (points de %)'
set autoscale y
set ytics autofreq
plot 0 notitle with lines lc rgb 'black', \
     fA using (t_of($0)):3 title tA with linespoints lw 1 pt 7 ps 0.5 lc rgb '#d62728', \
     fB using (t_of($0)):3 title tB with linespoints lw 1 pt 5 ps 0.5 lc rgb '#1f77b4'

# (c) erreur sur la periode
set title sprintf('Erreur sur la periode (consigne %.0f us)', T_us)
set ylabel 'Erreur de periode (us)'
set xlabel 'Temps depuis le debut du balayage (s)'
set format x '%g'
set offsets 0, 0, 30, 30
plot 0 notitle with lines lc rgb 'black', \
     fA using (t_of($0)):(okT($7) ? $6/1000.0 : 1/0) title tA with linespoints lw 1 pt 7 ps 0.5 lc rgb '#d62728', \
     fB using (t_of($0)):(okT($7) ? $6/1000.0 : 1/0) title tB with linespoints lw 1 pt 5 ps 0.5 lc rgb '#1f77b4'
unset multiplot
set offsets 0, 0, 0, 0
set terminal pngcairo size 1000,650 enhanced font 'Sans,11'
set format x '%g'
set xlabel ''

# ---------- 4. histogramme de l'erreur de periode ----------
bw = 5.0                                   # largeur de classe (us)
bin(x) = bw * floor(x / bw + 0.5)
set output 'plots/4_histogramme_erreur_periode.png'
set title sprintf('Distribution de l''erreur de periode (classes de %.0f us)', bw)
set xlabel 'Erreur de periode (us)'
set ylabel 'Nombre de mesures'
set autoscale x
set yrange [0:*]
set xtics autofreq
set style fill solid 0.5 border
set boxwidth bw * 0.45
plot fA using (okT($7) ? bin($6/1000.0) - bw*0.22 : 1/0):(1.0) smooth frequency \
          title tA with boxes lc rgb '#d62728', \
     fB using (okT($7) ? bin($6/1000.0) + bw*0.22 : 1/0):(1.0) smooth frequency \
          title tB with boxes lc rgb '#1f77b4'

set output
print 'Courbes ecrites dans ./plots/'
