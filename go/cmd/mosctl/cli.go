package main

// Pieces every command uses. A command fills a proto struct, calls one mos() method and
// passes the result to printIndex or printOK.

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
)

// Connection shared by every command in this process; redialed if --addr changes
var shared *mosclient.Client

func mos() *mosclient.Client {
	if shared == nil || shared.Addr() != addr {
		if shared != nil {
			shared.Close()
		}
		shared = mosclient.New(addr)
	}
	return shared
}

// printIndex is for _set calls: return printIndex(mos().AdjSet(adj))
func printIndex(index uint32, err error) error {
	if err != nil {
		return err
	}
	fmt.Printf("ok, index %d\n", index)
	return nil
}

func printOK(err error) error {
	if err != nil {
		return err
	}
	fmt.Println("ok")
	return nil
}

// delCmd is "del <name>" for any object deleted by name: delCmd("an adjacency", (*mosclient.Client).AdjDel)
func delCmd(what string, del func(c *mosclient.Client, name string) error) *cobra.Command {
	return &cobra.Command{
		Use:   "del <name>",
		Short: "Delete " + what,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			return printOK(del(mos(), args[0]))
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
