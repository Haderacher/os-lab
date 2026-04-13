savedcmd_lab2-1.mod := printf '%s\n'   lab2-1.o | awk '!x[$$0]++ { print("./"$$0) }' > lab2-1.mod
