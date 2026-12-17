#!/usr/bin/env python3
"""Linked ARM worker checks using an independent exact Fraction oracle."""
import argparse
from collections import Counter
from fractions import Fraction
from math import comb
from pathlib import Path
from numeric import Calc, answer, begin, take


def quantiles(calc, baseline=False):
    results = Counter()
    epsilon = Fraction(1, 10**36)
    for r in (1, 2, 3):
        for p in map(Fraction, ['1/10', '1/5', '1/3', '1/2', '2/3', '3/4']):
            q = Fraction()
            for k in range(6):
                q += comb(k+r-1, k)*p**r*(1-p)**k
                for delta in ((0,) if baseline else (-epsilon, 0, epsilon)):
                    expr = f'negbinomial_icdf({r},{p},{q+delta})'
                    expected = k + (delta > 0)
                    got = int(answer(calc, expr))
                    results[got-expected] += 1
                    if not baseline:
                        assert got == expected, (expr, got, expected)
    return results


def check(calc, reference=None):
    for expr, expected in (
        ('negbinomial(2,1/2,-3)', '0'),
        ('negbinomial(2,1/2,3/2)', '0'),
        ('negbinomial(2,1/2,3)', '1/8'),
        ('negbinomial(2,1/2,0)', '1/4'),
        ('negbinomial(2,1,0)', '1'),
        ('negbinomial(2,1,99)', '0'),
        ('negbinomial_cdf(2,1/2,1/2)', '1/4'),
        ('negbinomial_cdf(2,1/2,-1/2)', '0'),
        ('negbinomial_cdf(2,1/2,-1/2,1/2)', '1/4'),
        ('negbinomial_cdf(2,1/2,1/2,3/4)', '0'),
        ('negbinomial_cdf(2,1/2,5/4,3/4)', '0'),
        ('negbinomial_cdf(2,1,-1/2,1/2)', '1'),
        ('negbinomial_cdf(2,1,1/2)', '1'),
        ('negbinomial_icdf(1,1/2,1-1/2^80)', '79'),
        ('negbinomial_icdf(1,1/2,1-1/2^513)', '512'),
        ('negbinomial_icdf(1,1/10^330,1/10^330)', '0'),
        ('negbinomial(x,1/2,3)', '1/12*(1/2)^x*1/4*x*Gamma(x+3)/Gamma(x+1)'),
        ('negbinomial(2,p,3)', '4*p^2*(-p+1)^3'),
        ('negbinomial(2,x/2,3)', ('4*(-1/2*x+1)^3*(1/2*x)^2', '4*(1/2*x)^2*(-1/2*x+1)^3')),
        ('negbinomial(2,1/2,x+1)', ('1/8*(1/2)^x*Gamma(x+3)/((x+1)*Gamma(x+1))',
                                    '1/8*(1/2)^x*Gamma(x+3)/(Gamma(x+1)*(x+1))')),
        ('negbinomial_cdf(2,p,3)', '20*Beta(2,4,p)'),
        ('negbinomial_cdf(2,1/2,x)', 'Beta(2,x+1,1/2)*Gamma(x+3)/Gamma(x+1)'),
        ('negbinomial_cdf(2,x/2,3)', '20*Beta(2,4,1/2*x)'),
        ('negbinomial_cdf(2,1/2,-oo,oo)', '1'),
        ('negbinomial_cdf(1,1/10,1-1/10^30)', '1/10'),
        ('negbinomial_icdf(8,1/2,1)', 'oo'),
        ('negbinomial_icdf(8,1,1)', '0'),
        ('negbinomial_icdf(8,1/2,0)', '0'),
        ('binomial(-2,1/2,3)', '1/8'),
        ('binomial(-2,3,1/2)', '1/8'),
        ('binomial(5,2,1/2)', '5/16'),
    ):
        actual = answer(calc, expr)
        if isinstance(expected,tuple):
            # Both GCCs preserve their own Giac factor ordering.
            assert actual in expected, (expr,actual,expected)
        else:
            assert actual == expected, (expr,actual,expected)
        if reference and ('x' in expr or 'p' in expr):
            assert answer(reference,expr)==actual,(expr,actual)
    assert answer(calc, 'negbinomial_icdf(2,.3,.999)') == '25'
    assert answer(calc, 'negbinomial_icdf(1,1/2,1-1/2^514)', status=4) == 'undef'
    assert answer(calc, 'negbinomial_icdf(1,1/2,1/2^8192)', status=4) == 'undef'
    assert 'Bad Argument Value' in answer(calc, 'negbinomial_icdf(1,1/2,q)', status=4)
    assert answer(calc, 'negbinomial_icdf(10,.3,1-1/2^53)', status=4) == 'undef'
    assert answer(calc, 'negbinomial_icdf(2000,1/3,1/2)', status=4) == 'undef'
    for func, last in (('negbinomial', '2'), ('negbinomial_cdf','2'), ('negbinomial_icdf','1/2')):
        for r, p in (('2','0'),('2','3/2'),('2','1+1/10^36'),('2','-1/2'),('1/2','1/2'),('0','1/2')):
            assert 'Bad Argument Value' in answer(calc, f'{func}({r},{p},{last})', status=4)
    assert answer(calc,'13') == '13'
    begin(calc,'negbinomial(2,0,2)')
    calc.worker()
    assert take(calc)[0] == 4
    assert answer(calc,'ans') == '13'
    print('PASS support, intervals, invalid probability/order, endpoints, approximate controls, binomial compatibility and Ans')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path)
    options = parser.parse_args()
    if options.baseline:
        results = quantiles(Calc(options.baseline), baseline=True)
        assert results == {0:59, 1:49}, results
        print('R2 exact-jump error histogram', dict(results))
    c = Calc(options.elf)
    print('PASS exact quantile results', dict(quantiles(c)))
    check(c, Calc(options.baseline) if options.baseline else None)
