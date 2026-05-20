FROM ghcr.io/tigitlabs/devcontainer/base-ubuntu:main

RUN apt-get update && export DEBIAN_FRONTEND=noninteractive \
    && apt-get -y install --no-install-recommends \
    make \
    bash-completion \
    age \
    ripgrep \
    # Clean up
    && apt-get autoremove -y && apt-get clean -y \
    && rm -rf /var/lib/apt/lists/*
