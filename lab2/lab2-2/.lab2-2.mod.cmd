savedcmd_lab2-2.mod := printf '%s\n'   lab2-2.o | awk '!x[$$0]++ { print("./"$$0) }' > lab2-2.mod
