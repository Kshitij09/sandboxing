# Each OS has its own directory and Makefile; this forwards to the Linux one.
# Variables pass through: make trace ARGS="sh -c 'exit 3'"
STEPS = $(sort $(basename $(notdir $(patsubst %/,%,$(wildcard linux/steps/*.c linux/steps/*/)))))

all run test probe trace clean linux-sandbox scratch $(STEPS):
	$(MAKE) -C linux $@

.PHONY: all run test probe trace clean linux-sandbox scratch $(STEPS)
