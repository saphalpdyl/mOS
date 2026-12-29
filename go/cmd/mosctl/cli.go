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
	"strconv"
	"strings"
	"text/tabwriter"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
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

// newTable is for list and get output; Flush it when done
func newTable() *tabwriter.Writer {
	return tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
}

func printOK(err error) error {
	if err != nil {
		return err
	}
	fmt.Println("ok")
	return nil
}

// delCmd is "del <key>" for any object deleted by its key:
// delCmd("an adjacency", "<name|index>", (*mosclient.Client).AdjDel)
func delCmd(what, key string, del func(c *mosclient.Client, key string) error) *cobra.Command {
	return &cobra.Command{
		Use:   "del " + key,
		Short: "Delete " + what,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			return printOK(del(mos(), args[0]))
		},
	}
}

// keyMatches is for get: k from mosclient.ParseKey against one listed object
func keyMatches(k *mospb.Key, name string, index uint32) bool {
	if k.Name != "" {
		return name == k.Name
	}
	return index == k.Index
}

// Columns that point at another object: list shows both, get the index, or with
// --showname the name (the index when it has none, e.g. made inside mOS)
func refBoth(name string, index uint32) string {
	return fmt.Sprintf("%s (%d)", formatName(name), index)
}

func refIndex(_ string, index uint32) string {
	return strconv.FormatUint(uint64(index), 10)
}

func refName(name string, index uint32) string {
	if name == "" {
		return refIndex(name, index)
	}
	return name
}

func refStyle(showName bool) func(name string, index uint32) string {
	if showName {
		return refName
	}
	return refIndex
}

// keywords parses "key value" pairs, e.g. "type tun backend uknetdev"; only allowed keys
func keywords(args []string, allowed ...string) (map[string]string, error) {
	if len(args)%2 != 0 {
		return nil, fmt.Errorf("keyword %q has no value", args[len(args)-1])
	}

	kw := map[string]string{}
	for i := 0; i < len(args); i += 2 {
		k := args[i]
		if !slices.Contains(allowed, k) {
			return nil, fmt.Errorf("unknown keyword %q (%s)", k, strings.Join(allowed, ", "))
		}
		if _, dup := kw[k]; dup {
			return nil, fmt.Errorf("keyword %q given twice", k)
		}
		kw[k] = args[i+1]
	}
	return kw, nil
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
