FROM ubuntu:24.04

ARG ECL_VERSION=26.5.5
ARG EMSDK_VERSION=4.0.12
ARG JOBS=4

ENV DEBIAN_FRONTEND=noninteractive
ENV EMSDK_PATH=/opt/emsdk
ENV ECL_HOST=/opt/ecl-host
ENV ECL_WASM=/opt/ecl-wasm
ENV ECL_SRC=/opt/ecl-src

SHELL ["/bin/bash", "-c"]

RUN apt-get update && apt-get install -y \
	build-essential \
	ca-certificates \
	curl \
	git \
	python3 \
	m4 \
	file \
	pkg-config \
	libgmp-dev \
	libgc-dev \
	libffi-dev \
	&& rm -rf /var/lib/apt/lists/*

#  Install Emscripten.
RUN git clone --depth 1 --branch ${EMSDK_VERSION} \
	https://github.com/emscripten-core/emsdk.git \
	${EMSDK_PATH}

RUN cd ${EMSDK_PATH} \
	&& ./emsdk install ${EMSDK_VERSION} \
	&& ./emsdk activate ${EMSDK_VERSION}

#  Download ECL.
RUN mkdir -p ${ECL_SRC} \
	&& curl -fL \
	https://ecl.common-lisp.dev/static/files/release/ecl-${ECL_VERSION}.tgz \
	-o /tmp/ecl.tgz \
	&& tar -xzf /tmp/ecl.tgz \
		--strip-components=1 \
		-C ${ECL_SRC} \
	&& rm /tmp/ecl.tgz

WORKDIR ${ECL_SRC}

#  Build the native compiler.
RUN ./configure --prefix=${ECL_HOST} \
	&& make -j${JOBS} \
	&& make install \
	&& make distclean

ENV PATH=/opt/ecl-host/bin:${PATH}
ENV LD_LIBRARY_PATH=/opt/ecl-host/lib
ENV ECL_TO_RUN=/opt/ecl-host/bin/ecl

#  Build the WebAssembly-targeted runtime.
RUN source ${EMSDK_PATH}/emsdk_env.sh \
	&& emconfigure ./configure \
		--host=wasm32-unknown-emscripten \
		--build=x86_64-pc-linux-gnu \
		--with-cross-config=${ECL_SRC}/src/util/wasm32-unknown-emscripten.cross_config \
		--prefix=${ECL_WASM} \
		--disable-shared \
		--with-tcp=no \
		--with-cmp=no \
	&& emmake make -j${JOBS} \
	&& emmake make install

#  Verify that cross-compilation metadata exists.
RUN test -n "$(find ${ECL_WASM} -name target-info.lsp -print -quit)"

#  Automatically initialize the compilation environment.
RUN printf '%s\n' \
	'#!/bin/bash' \
	'set -e' \
	'source /opt/emsdk/emsdk_env.sh' \
	'exec "$@"' \
	> /usr/local/bin/toolchain \
	&& chmod +x /usr/local/bin/toolchain

WORKDIR /workspace

ENTRYPOINT ["/usr/local/bin/toolchain"]
CMD ["/bin/bash"]