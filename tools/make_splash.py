"""Adds a script to YouTube's splash screen: make_splash.py PAGE SCRIPT > NEW_PAGE"""
import re
import sys

page, script = (open(path, encoding="utf-8").read() for path in sys.argv[1:])
# The page allows only its own script, by its hash. It is a local file that
# loads nothing, so any script in it may run.
page, rules = re.subn(r"script-src '[^;]*;", "script-src 'unsafe-inline';", page)
body = page.rfind("</body>")
if rules != 1 or body < page.index("script-src '"):
    sys.exit("The splash screen is not as expected")
sys.stdout.reconfigure(encoding="utf-8", newline="")
sys.stdout.write(page[:body] + "<script>\n" + script + "</script>\n" + page[body:])
