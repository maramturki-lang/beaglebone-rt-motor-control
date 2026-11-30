# Makefile principal : compilation croisee (sur le PC) de tous les programmes utilisateur.
#
#   make                 -> compile tout (binaires dans <dossier>/build/)
#   make clean           -> supprime les binaires
#   make CROSS=/chemin/vers/bin/arm-none-linux-gnueabihf-   (si la chaine n'est pas dans le PATH)
#
# Les modules noyau (ker_mod_pwm_duty, ker_mod_speedMM) se compilent SUR LA CARTE :
#   cd ker_mod_pwm_duty && make

CROSS ?= arm-none-linux-gnueabihf-
export CROSS

APPS = pthread_TIM_ADC_PWM_FF duty_sweep regul_pid rt_latency

.PHONY: all clean check-toolchain $(APPS)

all: check-toolchain $(APPS)
	$(MAKE) -C pthread_TIM_ADC_PWM_FF maquette

$(APPS):
	$(MAKE) -C $@

check-toolchain:
	@command -v $(CROSS)gcc >/dev/null 2>&1 || { \
	  echo "Erreur : $(CROSS)gcc introuvable."; \
	  echo "Ajouter la chaine ARM au PATH ou lancer : make CROSS=/chemin/vers/bin/arm-none-linux-gnueabihf-"; \
	  exit 1; }

clean:
	for d in $(APPS); do $(MAKE) -C $$d clean; done
