# A template for an experiment (dev-script.sh; HANDOFF "Experiments"): copy it, then
#   SHELL_SCRIPT=experiments/<x>.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# This file is bash, sourced on the Mac once the phone's shell answers. Steps run on the phone as root, read-only unless RW=1.
#   step NAME 'commands'        output, exit status and timing go into <name>.script.txt
#   step NAME <<'X' ... X       several lines of commands
#   pull NAME /path...          files into <name>.pull/NAME/
#   pause SECONDS; note TEXT
# step returns the remote exit status and $STEP_OUT is its output file on the Mac, so steps can branch.
step who 'id; uname -a'
step largest-logs <<'X'
cd /private/var
find mobile/Library/Logs root/Library/Logs logs -type f -size +100k -printf '%s %p\n' 2>/dev/null | sort -rn | head
X
