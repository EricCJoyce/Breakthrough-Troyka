IMAGE := common-lisp-wasm

.PHONY: wasm cli clean

wasm:
	sudo docker run --rm --user "$$(id -u):$$(id -g)" \
		-e HOME=/tmp -e EMSDK_QUIET=1 -v "$(CURDIR):/workspace" \
		-w /workspace \
		$(IMAGE) bash build.sh gamestate.lsp features.lsp gamelogic.lsp

cli:
	sbcl --script build-cli-sbcl.lsp

clean:
	rm -f *.o
	rm -f *.a
	rm -f *.fasl
	rm -f gamelogic.js
	rm -f gamelogic.wasm
	rm -f breakthrough-cli