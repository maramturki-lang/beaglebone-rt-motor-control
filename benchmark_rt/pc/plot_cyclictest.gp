# plot_cyclictest.gp - histogrammes de latence cyclictest superposes
#
# Usage (sur le PC, dans ~/beaglebone-rt-motor-control/benchmark_rt) :
#   gnuplot -e "files='results/std_fifo_stress.hist results/rt_fifo_stress.hist'; \
#               out='plots/fifo_stress.png'; ttl='SCHED_FIFO sous charge'" pc/plot_cyclictest.gp
#
# Variables :
#   files : liste des fichiers .hist separes par des espaces (obligatoire)
#   out   : image PNG produite (defaut plots/histogrammes.png)
#   ttl   : titre du graphique
#
# Echelles logarithmiques sur les deux axes : la latence va de ~10 us a
# plusieurs ms, et les cas rares (1 sur 100 000) doivent rester visibles.

if (!exists("files")) { print "Erreur : donner files='a.hist b.hist ...'"; exit }
if (!exists("out")) out = 'plots/histogrammes.png'
if (!exists("ttl")) ttl = 'Histogramme des latences cyclictest'

# nom de l'essai = nom du fichier sans "results/" ni ".hist"
name(f) = (strstrt(f, 'results/') == 1 ? f[9:strlen(f)-5] : f[1:strlen(f)-5])

system('mkdir -p plots')
set terminal pngcairo size 1100,650 enhanced font 'Sans,11'
set output out
set datafile commentschars '#'
set title ttl noenhanced
set xlabel 'Latence de reveil (us)'
set ylabel 'Nombre de mesures'
set logscale xy
set xrange [1:*]
set yrange [0.8:*]
set format x '10^{%L}'
set format y '10^{%L}'
set grid xtics ytics mxtics
set key top right box opaque noenhanced

# les classes vides (0 mesure) sont ignorees : log(0) n'existe pas.
# Les points marquent aussi les latences rares isolees (1 seule mesure
# entre deux classes vides), que la courbe en escalier ne montre pas.
plot for [i=1:words(files)] word(files, i) \
     using ($1 > 0 ? $1 : 1/0):($2 > 0 ? $2 : 1/0) \
     with steps lw 2 lc i title name(word(files, i)), \
     for [i=1:words(files)] word(files, i) \
     using ($1 > 0 ? $1 : 1/0):($2 > 0 ? $2 : 1/0) \
     with points pt 7 ps 0.6 lc i notitle

set output
print 'Image ecrite : ', out
