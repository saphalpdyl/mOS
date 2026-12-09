package main

import (
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"

	"github.com/chzyer/readline"
	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
)

// Set at build time by go/Makefile from `git describe`; "dev" for a plain `go build`
var version = "dev"

// Terminal colors; emptied by noColor() when the output is not a terminal
var (
	accent = "\x1b[38;5;45m"
	green  = "\x1b[38;5;42m"
	red    = "\x1b[38;5;203m"
	bold   = "\x1b[1m"
	dim    = "\x1b[2m"
	reset  = "\x1b[0m"
)

func noColor() {
	accent, green, red, bold, dim, reset = "", "", "", "", "", ""
}

// printBanner shows where mosctl will send commands and whether mctrl answers there
func printBanner(addr string, reachErr error) {
	bar := accent + "▍" + reset

	fmt.Printf("\n  %s%smOS%s  %s%s%s\n", bar, bold, reset, dim, version, reset)
	fmt.Printf("  %s%ssrv6 dataplane%s\n\n", bar, dim, reset)
	fmt.Printf("  %saddress%s  %s\n", dim, reset, addr)

	if reachErr == nil {
		fmt.Printf("  %sstatus%s   %s●%s reachable\n", dim, reset, green, reset)
	} else {
		fmt.Printf("  %sstatus%s   %s●%s unreachable %s(%v)%s\n", dim, reset, red, reset, dim, reachErr, reset)
	}

	fmt.Printf("\n  %s\"help\" lists commands, \"exit\" or Ctrl+D quits%s\n\n", dim, reset)
}

// checkReachable opens and closes one connection, without sending a request
func checkReachable(addr string) error {
	client, err := mosclient.Dial(addr)
	if err != nil {
		return err
	}
	return client.Close()
}

// runShell reads one line at a time and runs it as if it were typed after "mosctl"
func runShell(shellAddr string) error {
	home, _ := os.UserHomeDir()

	rl, err := readline.NewEx(&readline.Config{
		Prompt:       "mos> ",
		HistoryFile:  filepath.Join(home, ".mosctl_history"),
		AutoComplete: completer(newRootCmd(shellAddr, true)),
	})
	if err != nil {
		return err
	}
	defer rl.Close()

	if !readline.DefaultIsTerminal() {
		noColor()
	}
	printBanner(shellAddr, checkReachable(shellAddr))

	for {
		line, err := rl.Readline()
		if errors.Is(err, readline.ErrInterrupt) {
			continue
		}
		if errors.Is(err, io.EOF) {
			return nil
		}
		if err != nil {
			return err
		}

		words := strings.Fields(line)
		if len(words) == 0 {
			continue
		}
		if words[0] == "exit" || words[0] == "quit" {
			return nil
		}

		root := newRootCmd(shellAddr, true)
		root.SetArgs(words)
		root.Execute() // cobra already printed any error
	}
}

// completer offers command and subcommand names on Tab
func completer(root *cobra.Command) *readline.PrefixCompleter {
	var items []readline.PrefixCompleterInterface
	for _, cmd := range root.Commands() {
		items = append(items, completerItem(cmd))
	}
	items = append(items, readline.PcItem("exit"))

	return readline.NewPrefixCompleter(items...)
}

func completerItem(cmd *cobra.Command) readline.PrefixCompleterInterface {
	var children []readline.PrefixCompleterInterface
	for _, sub := range cmd.Commands() {
		children = append(children, completerItem(sub))
	}

	return readline.PcItem(cmd.Name(), children...)
}
