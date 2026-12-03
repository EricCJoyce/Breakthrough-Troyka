# [Breakthrough](https://www.ericjoycefilm.com/wastesoftime/boardgames/breakthrough-troyka/)
Notes on the creation of Breakthrough (by Troyka)

## Docker container to compile Common Lisp to WebAssembly
Create the container.
```
sudo docker build -t common-lisp-wasm .
```

Confirm its existence.
```
sudo docker images
```

Kill the container.
```
sudo docker image rm common-lisp-wasm
```









## Game logic module

![Game Logic Schema](Game_Logic_Schema.png)

The **game-logic module** maintains the current state of the actual game (rather than hypothetical states that appear during planning).
The module exports the following functions:
- `_gamestate_buffer_client();`
- `_moves_buffer_client();`
- `_features_buffer_client();`
- `_initialize_client();`
- `_load_state_client();`
- `_save_state_client();`
- `_now_to_move_client();`
- `_is_empty_client();`
- `_is_white_client();`
- `_is_black_client();`
- `_get_moves_client();`
- `_get_moves_index_client();`
- `_interpret_client();`
- `_make_move_client();`
- `_try_move_client();`
- `_is_win_client();`
- `_is_terminal_client();`
- `_draw_client();`



```
sudo make wasm
```

And then:
```
sudo make clean
```


Install Steel-Bank Common Lisp:
```
sudo apt install sbcl
```

Compile the executable `./breakthrough-cli`:
```
sbcl --script build-cli-sbcl.lsp
```


## Citation
If this code was helpful to you, please cite this repository.

```
@misc{breakthrough-troyka,
  title={Troyka's Breakthrough in Common Lisp},
  author={Eric C. Joyce},
  year={2025},
  publisher={Github},
  journal={GitHub repository},
  howpublished={\url{https://github.com/EricCJoyce/Breakthrough-Troyka}}
}
```
