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





```
sudo make wasm
```
