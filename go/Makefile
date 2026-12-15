.PHONY: build clean mosctl run install

# Tag if HEAD is tagged, else tag-N-gHASH, else just the hash; -dirty with uncommitted changes
VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)
LDFLAGS := -X main.version=$(VERSION)
BUILD_TO ?= $(CURDIR)/bin/mosctl

# Every Go program under cmd/, into bin/
build: mosctl

mosctl:
	go build -ldflags "$(LDFLAGS)" -o bin/mosctl ./cmd/mosctl

mosctl-agnostic:
	CGO_ENABLED=0 go build -ldflags "$(LDFLAGS)" -o $(BUILD_TO) ./cmd/mosctl

# make run ARGS="list adj"   (ADDR=host:port to change the default 10.0.0.2:7600)
run: mosctl
	bin/mosctl $(if $(ADDR),--addr $(ADDR)) $(ARGS)

# Into ~/go/bin (on your PATH), so plain `mosctl` works from anywhere
install:
	go install -ldflags "$(LDFLAGS)" ./cmd/mosctl

clean:
	rm -rf bin
