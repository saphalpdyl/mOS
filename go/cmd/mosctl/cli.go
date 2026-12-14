package main

// Pieces every command uses. A command builds its request and hands it to sendIndex or sendOK.

import (
	"bufio"
	"fmt"
	"maps"
	"os"
	"path/filepath"
	"slices"
	"strings"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

// send opens a connection, sends one request and closes the connection
func send(req *mospb.Request) (*mospb.Reply, error) {
	client, err := mosclient.Dial(addr)
	if err != nil {
		return nil, err
	}
	defer client.Close()

	return client.Do(req)
}

// sendIndex is for _set requests: prints the index mOS gave the object
func sendIndex(req *mospb.Request) error {
	reply, err := send(req)
	if err != nil {
		return err
	}
	fmt.Printf("ok, index %d\n", reply.Index)
	return nil
}

func sendOK(req *mospb.Request) error {
	if _, err := send(req); err != nil {
		return err
	}
	fmt.Println("ok")
	return nil
}

// delCmd is "del <name>" for any object deleted by name
func delCmd(what string, req func(name string) *mospb.Request) *cobra.Command {
	return &cobra.Command{
		Use:   "del <name>",
		Short: "Delete " + what,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			return sendOK(req(args[0]))
		},
	}
}

// pick looks s up in a name -> value map; the error lists the valid names
func pick[T any](what string, choices map[string]T, s string) (T, error) {
	v, ok := choices[s]
	if !ok {
		names := slices.Sorted(maps.Keys(choices))
		return v, fmt.Errorf("unknown %s %q (%s)", what, s, strings.Join(names, ", "))
	}
	return v, nil
}

// Directory of the .moscfg being loaded; relative paths inside it start there
var configDir string

func parsePath(s string) string {
	if configDir != "" && !filepath.IsAbs(s) {
		s = filepath.Join(configDir, s)
	}
	return filepath.Clean(s)
}

// eachLine calls fn with the words of every line that is not blank or a # comment.
// An error is returned as path:line: error.
func eachLine(path string, fn func(line int, words []string) error) error {
	f, err := os.Open(path)
	if err != nil {
		return err
	}
	defer f.Close()

	scan := bufio.NewScanner(f)
	for line := 1; scan.Scan(); line++ {
		words := strings.Fields(scan.Text())
		if len(words) == 0 || strings.HasPrefix(words[0], "#") {
			continue
		}
		if err := fn(line, words); err != nil {
			return fmt.Errorf("%s:%d: %w", path, line, err)
		}
	}
	return scan.Err()
}
