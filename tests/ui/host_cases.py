#!/usr/bin/env python3
"""Default host behavior coverage. Every replaced scenario names its mandatory linked-device gate.
No XFAILs are counted as passes. To reproduce an archived expectation use HP39_UI_CASE=name."""
import os,subprocess,sys
from pathlib import Path
binary=Path(sys.argv[1]).resolve()
repl={
 'templatesAndModes':'restored-natural-input-slots, old-curve-menu-to-live-XY/params, full-command-info, r6-object-and-repaint',
 'navigation':'focus-and-HOME-APPS, old-curve-menu-to-live-XY/params, r6-object-and-repaint',
 'drafts':'native-calculator-and-grid, history-3d-and-drafts',
 'draftsAndSlots':'focus-and-HOME-APPS, history-3d-and-drafts',
 'autoFit':'current-integral-box-table-lists-and-repaint, curve-sampling-and-bitmap-ownership',
 'adoption':'curve-sampling-and-bitmap-ownership, live-pending-worker',
 'integralForm':'current-integral-box-table-lists-and-repaint',
 'listEditing':'current-integral-box-table-lists-and-repaint, study-data-inspection',
 'historyBrowse':'selection-history-packed-pixels, current-integral-box-table-lists-and-repaint',
 'naturalEditFrames':'restored-natural-input-slots, old-curve-menu-to-live-XY/params',
 'stableCard':'current-integral-box-table-lists-and-repaint',
 'resultView':'selection-history-packed-pixels, current-integral-box-table-lists-and-repaint',
 'traceTable':'current-integral-box-table-lists-and-repaint, old-curve-menu-to-live-XY/params, r6-object-and-repaint',
 'regionEntry':'current-integral-box-table-lists-and-repaint',
}
if __name__=='__main__':
 names=subprocess.check_output([str(binary),'--list'],text=True).splitlines()
 assert len(names)==len(set(names)) and set(repl)<=set(names)
 selected=os.environ.get('HP39_UI_CASE')
 if selected:
  if selected not in names:raise SystemExit('unknown UI case: '+selected)
  subprocess.run([str(binary),selected],check=True);print('Selected host case passed:',selected)
 else:
  for n in names:
   if n in repl:print('Historical mock replaced:',n,'=>',repl[n],flush=True)
   else:subprocess.run([str(binary),n],check=True)
  print('Host assertions passed:',len(names)-len(repl),'    Mandatory ARM replacements:',len(repl))
