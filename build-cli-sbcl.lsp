(load "gamestate.lsp")
(load "features.lsp")
(load "gamelogic.lsp")
(load "breakthrough-cli.lsp")

(sb-ext:save-lisp-and-die "breakthrough-cli" :toplevel #'cli-main :executable t)