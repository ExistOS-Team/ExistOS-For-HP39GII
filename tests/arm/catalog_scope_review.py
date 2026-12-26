"""Reproducible *bounded* ordinary mathematics missing-command inventory.
Only the explicitly reviewed scientific/school/engineering spellings below
are classified. Other parser registrations, aliases, language constructs
and platform services are not claimed as supported calculator commands.
"""
from argparse import ArgumentParser
from collections import Counter
import csv
from pathlib import Path
from numeric import Calc, answer
from math_release import inventory
from catalog_expansion_review import CASES, EXTRA_CASES, FINAL_ALG_CASES, STAT_EXAMPLES, FORMULAS

EQUIVALENT = {
 'identity':('idn','identity(3)','idn(3)'), 'norm':('l2norm','norm([3,4])','l2norm([3,4])'),
 'sorted':('sort','sorted([3,1,2])','sort([3,1,2])'), 'sorta':('sort','sorta([3,1,2])','sort([3,1,2])'),
 'scalarProduct':('dot','scalarProduct([1,2],[3,4])','dot([1,2],[3,4])'),
 'polar2rectangular':('rectangular_coordinates','polar2rectangular([2,0])','rectangular_coordinates([2,0])'),
 'matrix_norm':('frobenius_norm','matrix_norm([[1,0],[0,2]])','frobenius_norm([[1,0],[0,2]])'),
 'maxnorm':('linfnorm','maxnorm([1,-4])','linfnorm([1,-4])'),
 'derive':('diff','derive(x^2,x)','diff(x^2,x)'),
 'normald_cdf':('normal_cdf','normald_cdf(0,1,0)','normal_cdf(0,1,0)'),
 'normald_icdf':('normal_icdf','normald_icdf(0,1,1/2)','normal_icdf(0,1,1/2)'),
}
NOT_CALL = {'acsch':'ordinary sample unchanged', 'asech':'ordinary sample unchanged',
 'beta_cdf':'historical ordinary sample unchanged', 'gamma_cdf':'historical ordinary sample unchanged',
 'besselI':'historical not implemented', 'besselJ':'historical not implemented',
 'intersection':'ordinary list sample unchanged', 'intersect':'syntax operator, ordinary call rejected'}
DEFER = {
 'sin_regression':'ordinary four-point sample did not finish in model timeout',
 'logistic_regression':'ordinary four-point sample rejects insufficient data; valid dataset still needed',
 'powexpand':'sample unchanged; intended useful overload needs oracle',
 'minor_det':'sample did not match assumed minor; signature needs oracle',
 'interval2center':'sample unchanged; intended interval type needs oracle',
 'sum_riemann':'tested simple candidate arity rejected; valid form needs oracle',
 'solve_zero_extremum':'not validated',
}
# Enumerate only named ordinary math families, not unrelated backend features.
EXTRA = '''abscissa accumulate_head_tail add angle angleat areaat atrig2ln cauchyd cauchyd_cdf cauchyd_icdf cdf ceiling chisquared chisquared_cdf chisquared_icdf chisquaret colspace covariance_correlation cross_ratio crossproduct dotprod eigenvalues eigenvectors equation exp2list expln expln2trig exponentiald exponentiald_cdf exponentiald_icdf expr expression fft_mult_size filter imag identity integrer interp inter_unique interval2center list2exp matrix_norm maxnorm mediane normalt orthogonal polar pole polynom powerpc randchisquare randchisquared randexp randfisher randfisherd randmarkov randmultinomial randnormald random randperm randpoisson randvector randstudent randstudentd rational_det rationalroot real rowAdd rows scalar_product signe sincos singular sorta sorted studentd studentd_cdf studentd_icdf studentt substituer tan2sincos2 trig truncate uniformd uniformd_cdf uniformd_icdf vector vecteur weibulld weibulld_cdf weibulld_icdf
gaussquad linear_interpolate multinomial normalize count quartile1 quartile3 tchebyshev2 laguerre fft ifft spline isfinite is_polynomial realproot conjugate_gradient jacobi_linsolve randmatrix randgeometric randrange matpow combine pow2exp'''
def main(old,new,out):
  base=Calc(old)
  names,linked,base_rows,_=inventory(old,base)
  funcs=dict(zip(names,linked)); surface={r[0] for r in base_rows}
  added={e.split('(',1)[0]:e for e in (CASES|EXTRA_CASES|FINAL_ALG_CASES)} | STAT_EXAMPLES
  universe=set(EXTRA.split())|set(EQUIVALENT)|set(NOT_CALL)|set(DEFER)|set(added)
  final=Calc(new)
  _,_,new_rows,_=inventory(new,final)
  final_names={r[0] for r in new_rows}
  assert new_rows[:len(base_rows)]==base_rows
  assert set(added)<=final_names and set(FORMULAS)<=final_names
  print('PASS all baseline name/recipe/category/caret/frequency/flags records unchanged in order')
  fixed={
    'cdf':([('cdf([1,2,3,4],2.5)','1/4','1/2'),('cdf([1,2,3,4],3.5)','1/2','3/4')],
           'Independent generic CDF entry not added in frozen batch; direct input works'),
    'studentt':([('studentt([10.75,25],10,2,0)','0','1')],
           'Independent t-test entry not added in frozen batch; direct input works'),
    'uniformd':([('uniformd(0,4,5)','1/4','0'),('uniform(0,4,5)','1/4','0')],
           'Canonical uniform is already surfaced and fixed; uniformd variant not duplicated in frozen batch'),
  }
  rows=[]
  for n in sorted(universe,key=str.lower):
    if n in added:
      tag='new_verified_command'; detail=added[n]
    elif n in surface:
      tag='already_surface'; detail='exact canonical name in baseline MATH'
    elif n in EQUIVALENT:
      canonical,expr,control=EQUIVALENT[n]
      try:
        v,w=answer(base,expr),answer(base,control)
      except (AssertionError,ValueError) as exc:
        tag='pending_validation'; detail=str(exc)
      else:
        if v==w: tag='verified_overlap';detail=f'{canonical}; {expr} and {control} -> {v}'
        else: tag='pending_validation';detail=f'{expr} -> {v}; {control} -> {w}'
    elif n in fixed:
      tests,reason=fixed[n]
      for expression,old_value,new_value in tests:
        assert answer(base,expression)==old_value
        assert answer(final,expression)==new_value
      tag='baseline_mismatch_fixed_not_listed'
      detail='; '.join(f'{expression}: baseline {old_value} -> final {new_value}' for expression,old_value,new_value in tests)+'; '+reason
    elif n in NOT_CALL:
      tag='not_callable_or_unimplemented'; detail=NOT_CALL[n]
    elif n in DEFER:
      tag='pending_validation'; detail=DEFER[n]
    else:
      aliases=sorted(x for x in surface if funcs.get(n) and funcs.get(n)==funcs.get(x))
      if aliases:
        tag='same_dispatch_candidate';detail='same function/quote bit only; '+','.join(aliases)
      else:
        tag='pending_validation';detail='no independent useful normal-input example yet'
    rows.append((n,tag,detail))
  with out.open('w',newline='') as fp:
    w=csv.writer(fp,delimiter='\t',lineterminator='\n')
    w.writerow(['spelling','classification','evidence']);w.writerows(rows)
  print('Scoped missing-name candidates:',len(rows),dict(Counter(r[1] for r in rows)))
  print('Baseline MATH canonical rows',len(surface),'; registered parser spellings aggregate',len(names))
  print('Final catalog rows',len(new_rows),'including',len(FORMULAS),'formulas')
  print('9 separate formula recipes, not CAS names:',','.join(FORMULAS))
if __name__=='__main__':
 p=ArgumentParser(description=__doc__)
 p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path)
 a=p.parse_args();main(a.old,a.new,a.out)
