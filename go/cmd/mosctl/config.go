package main

import (
	"path/filepath"

	"github.com/spf13/cobra"
)

func loadConfigCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "load-config <path>",
		Short: "Run each line of a .moscfg file as a mosctl command; stops at the first error",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			path := parsePath(args[0])
			cfgAddr := addr

			prevDir := configDir
			configDir = filepath.Dir(path)
			defer func() { configDir = prevDir }()

			return eachLine(path, func(_ int, words []string) error {
				// Fresh tree per line, so one line's flags never carry over to the next
				root := newRootCmd(cfgAddr, true)
				root.SilenceErrors = true // the error comes back with its line number instead
				root.SetArgs(words)
				return root.Execute()
			})
		},
	}
}
