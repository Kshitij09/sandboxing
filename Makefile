# Each OS has its own directory and Makefile; this forwards to the Linux one.
# Variables pass through: make trace ARGS="sh -c 'exit 3'"
all run test probe trace clean linux-sandbox become spawn scratch:
	$(MAKE) -C linux $@

.PHONY: all run test probe trace clean linux-sandbox become spawn scratch
