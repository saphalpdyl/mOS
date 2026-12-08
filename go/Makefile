.PHONY: build clean mosctl run install

# Every Go program under cmd/, into bin/
build: mosctl

mosctl:
	go build -o bin/mosctl ./cmd/mosctl

# make run ARGS="list adj"   (ADDR=host:port to change the default 10.0.0.2:7600)
run: mosctl
	bin/mosctl $(if $(ADDR),--addr $(ADDR)) $(ARGS)

# Into ~/go/bin (on your PATH), so plain `mosctl` works from anywhere
install:
	go install ./cmd/mosctl

clean:
	rm -rf bin
