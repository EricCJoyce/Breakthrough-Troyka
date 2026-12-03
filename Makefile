IMAGE := common-lisp-wasm

.PHONY: wasm test clean

wasm:
	sudo docker run --rm --user "$$(id -u):$$(id -g)" \
		-e HOME=/tmp -e EMSDK_QUIET=1 -v "$(CURDIR):/workspace" \
		$(IMAGE) bash build.sh gamestate.lsp features.lsp gamelogic.lsp

test: wasm
	sudo docker run --rm --user "$$(id -u):$$(id -g)" \
		-e HOME=/tmp -e EMSDK_QUIET=1 -v "$(CURDIR):/workspace" \
		$(IMAGE) node test.cjs

clean:
	rm -f *.o
	rm -f *.a
	rm -f gamelogic.js
	rm -f gamelogic.wasm

.PHONY: perft

perft:
	sudo docker run --rm --user "$$(id -u):$$(id -g)" \
		-e HOME=/tmp -e EMSDK_QUIET=1 -v "$(CURDIR):/workspace" \
		$(IMAGE) node perft.cjs

.PHONY: cli

cli:
	sudo docker run --rm --user "$$(id -u):$$(id -g)" \
		-e HOME=/tmp -e EMSDK_QUIET=1 -v "$(CURDIR):/workspace" \
		-w /workspace \
		$(IMAGE) /opt/ecl-host/bin/ecl -norc -shell build-cli.lsp