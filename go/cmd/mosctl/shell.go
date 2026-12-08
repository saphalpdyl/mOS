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
)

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

	fmt.Printf("connected to %s; \"help\" lists commands, \"exit\" or Ctrl+D quits\n", shellAddr)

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
