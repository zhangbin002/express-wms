FROM ubuntu:22.04 AS builder

ARG UBUNTU_MIRROR=http://mirrors.aliyun.com/ubuntu
ARG UBUNTU_PORTS_MIRROR=http://mirrors.aliyun.com/ubuntu-ports
ENV DEBIAN_FRONTEND=noninteractive

RUN sed -i \
        -e "s|http://archive.ubuntu.com/ubuntu|${UBUNTU_MIRROR}|g" \
        -e "s|http://ports.ubuntu.com/ubuntu-ports|${UBUNTU_PORTS_MIRROR}|g" \
        /etc/apt/sources.list \
    && apt-get update \
    && apt-get install --no-install-recommends -y \
        build-essential \
        ca-certificates \
        cmake \
        libsqlite3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY shared ./shared
COPY services/wms ./services/wms
RUN cmake -S services/wms -B build \
        -DBUILD_TESTING=OFF \
        -DWMS_COPY_ENV=OFF \
        -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --target wms_server --parallel

FROM ubuntu:22.04

ARG UBUNTU_MIRROR=http://mirrors.aliyun.com/ubuntu
ARG UBUNTU_PORTS_MIRROR=http://mirrors.aliyun.com/ubuntu-ports
ENV DEBIAN_FRONTEND=noninteractive

RUN sed -i \
        -e "s|http://archive.ubuntu.com/ubuntu|${UBUNTU_MIRROR}|g" \
        -e "s|http://ports.ubuntu.com/ubuntu-ports|${UBUNTU_PORTS_MIRROR}|g" \
        /etc/apt/sources.list \
    && apt-get update \
    && apt-get install --no-install-recommends -y \
        ca-certificates \
        libsqlite3-0 \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --create-home --uid 10001 wms \
    && mkdir -p /data \
    && chown wms:wms /data

COPY --from=builder /src/build/wms_server /usr/local/bin/wms_server

USER wms
WORKDIR /data
VOLUME ["/data"]
EXPOSE 9090
CMD ["/usr/local/bin/wms_server"]
