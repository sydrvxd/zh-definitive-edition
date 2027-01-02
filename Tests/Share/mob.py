"""Reads a recording like the game does when a match is shared, and lets the check of the server decide: mob.py <recording *.rep>"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Tools', 'MatchLog'))
import receiver, zhm

try:
	match = zhm.parse(zhm.pack(open(sys.argv[1], 'rb').read()), receiver.read_maps())
except zhm.Refused as reason:
	sys.exit('FAILED  refused: %s' % reason)
men = max((count for _, order, _, _, count, values in match.orders if order == 1 and not values[0]), default=0)
print('%s  the mob selects %d men at once, the server takes the match' % ('ok    ' if men > 1 else 'FAILED', men))
sys.exit(men < 2)
