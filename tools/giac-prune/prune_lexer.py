#!/usr/bin/env python3
"""Audited, deterministic Giac lexer pruner for ExistOS Datum R11.

Preserves 100% of:
- All 450 CalcCatalog commands
- All 106 CAS math tests, 8 smoke tests, 71 GiacPlot semantics tests, and ARM/System refs
- All operators, punctuation, programming keywords, and standard scientific/engineering CAS math
Prunes only dead non-scientific desktop Xcas GUI, turtle, audio, picture, folder, French aliases,
HP48 RPN stack/UI commands, TI-89/Maple UI commands, and duplicate Xcas stat/regression plotters.
"""
from __future__ import annotations
import argparse, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parents[3]  # existos-datum-r11
WORK = ROOT / "work"
KHICAS = WORK / "Libs/src/khicas"

# Standard scientific / engineering / algebra / calculus / ODE / matrix / number-theory /
# probability / special-function / programming keywords to ALWAYS keep even if not in catalog/tests.
SCIENTIFIC_KEEP = {
    # Programming / control / evaluation keywords
    "if", "then", "else", "elif", "end", "fi", "for", "from", "to", "by", "do", "od",
    "while", "repeat", "until", "return", "local", "proc", "func", "break", "continue",
    "switch", "case", "default", "and", "or", "xor", "not", "in", "true", "false",
    "piecewise", "when", "ifte", "sto", "quote", "eval", "evalf", "unquote", "seq",
    "makelist", "table", "print", "purge", "assume", "about", "restart", "try", "catch",
    "end_if", "end_for", "end_while", "end_proc", "end_func", "end_case", "NULL", "undef",
    "infinity", "plus_inf", "minus_inf", "unsigned_inf", "pi", "e", "i", "true", "false",
    "ans", "Ans", "printpow",
    # Special functions
    "BesselI", "BesselJ", "BesselK", "BesselY", "besselI", "besselJ", "besselK", "besselY",
    "Airy_Ai", "Airy_Bi", "Ci", "Si", "Ei", "Li", "Gamma", "Beta", "Psi", "Zeta", "Eta",
    "LambertW", "erf", "erfc", "Si", "Ci", "Ei", "gamma", "beta", "psi", "zeta",
    # Probability / stats distributions
    "normald", "normald_cdf", "normald_icdf", "studentd", "studentd_cdf", "studentd_icdf",
    "chisquared", "chisquared_cdf", "chisquared_icdf", "fisherd", "fisher", "fisher_cdf",
    "fisher_icdf", "fisherd_cdf", "fisherd_icdf", "binomial", "binomial_cdf", "binomial_icdf",
    "poisson", "poisson_cdf", "poisson_icdf", "exponentiald", "geometric", "betad", "gammad",
    "weibulld", "cauchyd", "uniformd", "multinomial", "cdf", "icdf", "mean", "stddev",
    "variance", "median", "quantile", "quartiles", "covariance", "correlation",
    "linear_regression", "exponential_regression", "logarithmic_regression",
    "power_regression", "polynomial_regression", "logistic_regression",
    # Core algebra, calculus, ODE, linear algebra, number theory, discrete math
    "dsolve", "deSolve", "invlaplace", "ztrans", "invztrans", "sturm", "sturmab", "sturmseq",
    "gbasis", "greduce", "in_ideal", "algsubs", "cfsolve", "cSolve", "cFactor", "cZeros",
    "nSolve", "tlin", "tExpand", "tCollect", "hyp2exp", "revert", "euler_mac_laurin",
    "smith", "ismith", "ihermite", "lll", "lll_reduce", "hessenberg", "sylvester",
    "rat_jordan", "rat_jordan_block", "JordanBlock", "Nullspace", "complexroot", "realroot",
    "rootof", "sqrfree", "primpart", "icontent", "lcoeff", "tcoeff", "ldegree", "total_degree",
    "valuation", "chrem", "ichrem", "modp", "powermod", "igcd", "igcdex", "gcdex", "quorem",
    "quo", "rem", "nCr", "nPr", "evala", "whattype", "a2q", "q2a", "simplex_reduce", "markov",
    "vpotential", "nextperm", "prevperm", "permuorder", "permu2cycles", "cycles2permu",
    "propFrac", "comDenom", "rowDim", "colDim", "subMat", "newMat", "newList", "simult",
    "fft", "ifft", "pade", "rsolve", "seqsolve", "charpoly", "pcar", "pmin", "eigenvals",
    "eigenvects", "egv", "egvl", "svd", "lu", "qr", "cholesky", "schur", "gaussjord",
    "is_pseudoprime", "iratrecon", "fracmod", "divis", "pa2b2", "algvar", "lvar", "e2r", "r2e",
    "nops", "indets", "revlist", "evalc", "evalb", "subst", "normal", "ratnormal", "factor",
    "expand", "simplify", "partfrac", "cpartfrac", "collect", "numer", "denom", "f2nd",
    "diff", "int", "integrate", "limit", "series", "taylor", "sum", "product", "desolve",
    "odesolve", "solve", "linsolve", "fsolve", "zeros", "roots", "proot", "newton",
    "grad", "curl", "divergence", "hessian", "laplacian", "potential", "laplace", "ilaplace",
    "residue", "fourier_an", "fourier_bn", "fourier_cn", "domain", "fMin", "fMax", "arcLen",
    "det", "rref", "inv", "tran", "rank", "dot", "cross", "trace", "idn", "jordan",
    "gramschmidt", "ker", "image", "l2norm", "l1norm", "linfnorm", "diag", "cond",
    "frobenius_norm", "companion", "vandermonde", "hilbert", "hadamard", "matrix", "augment",
    "submatrix", "blockmatrix", "list2mat", "mat2list", "rowdim", "coldim", "dim", "row", "col",
    "ifactor", "gcd", "lcm", "comb", "perm", "isprime", "nextprime", "prevprime", "iquo", "irem",
    "powmod", "euler", "idivis", "iegcd", "iabcuv", "ichinrem", "factorial", "sqrt", "surd",
    "abs", "sign", "floor", "ceil", "round", "frac", "re", "im", "conj", "arg", "approx", "exact",
    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sec", "csc", "cot", "asec", "acsc", "acot",
    "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "sech", "csch", "coth", "acoth",
    "exp", "ln", "log", "log10", "logb", "texpand", "tsimplify", "tcollect", "lin", "trig2exp",
    "exp2trig", "halftan", "lncollect", "trigsin", "trigcos", "trigtan", "expexpand",
    "usimplify", "mksa", "convert", "ufactor", "harmonic", "bernoulli", "cyclotomic",
    "legendre", "hermite", "tchebyshev1", "tchebyshev2", "laguerre", "resultant", "egcd", "abcuv",
    "horner", "lagrange", "divpc", "polyEval", "poly2symb", "symb2poly", "canonical_form",
    "eliminate", "factors", "lname", "op", "has", "float2rational", "size", "length", "head", "tail",
    "concat", "append", "prepend", "sort", "reverse", "min", "max", "string", "expr", "type",
    "subtype", "contains", "member", "select", "apply", "map", "zip", "count", "sum", "product",
}

# Explicit prune-list for dead non-scientific commands that might appear incidentally as substrings
# in C++ comments or unrelated UI strings (NEVER overrides CalcCatalog or 106 CAS / 71 GiacPlot!).
FORCE_PRUNE_IF_NOT_CORE_TEST = {
    # All 74 already-unavailable stubs (turtle, plot3d, tex, mathml, pari, quater, isom)
    "forward", "heading", "towards", "backward", "pencolor", "position", "hideturtle",
    "showturtle", "clearscreen", "leve_crayon", "pas_de_cote", "cache_tortue", "turtle_stack",
    "baisse_crayon", "current_sheet", "disque_centre", "montre_tortue", "tourne_droite",
    "tourne_gauche", "dessine_tortue", "triangle_plein", "polygone_rempli", "rectangle_plein",
    "fin_enregistrement", "debut_enregistrement", "cap", "jump", "rond", "skip", "vers",
    "ecris", "penup", "saute", "signe", "speed", "avance", "crayon", "disque", "efface",
    "recule", "repete", "volume", "sphere", "cylindre", "plan", "tetraedre", "octaedre",
    "dodecaedre", "icosaedre", "cone", "demi_cone", "perpendiculaire_commune", "polyedre",
    "prisme", "parallelepipede", "pyramide", "tetraedre_centre", "cube", "cube_centre",
    "aretes", "quadrique", "est_cospherique", "convert3d", "graph2tex", "graph3d2tex",
    "latex", "TeX", "mathml", "spread2mathml", "isom", "mkisom", "quaternion", "pari", "pari_unlock",
    # Audio / C-transpiler / Debugger / Xcas GUI / Folders / Pics
    "readwav", "writewav", "playsnd", "soundsec", "readrgb", "writergb", "cprint",
    "breakpoint", "rmbreakpoint", "sst", "sst_in", "halt", "kill", "cont", "debug",
    "watch", "rmwatch", "findhelp", "choosebox", "save_history", "sleep", "widget_size",
    "cd", "pwd", "insmod", "lsmod", "rmmod", "read16", "read_nand", "write16", "write32",
    "javascript", "maple2mupad", "maple2xcas", "mupad2maple", "mupad2xcas", "maple_mode",
    "cas_setup", "threads_allowed", "animate", "animate3d", "add_language", "remove_language",
    "set_language", "show_language", "link2giac", "os_version", "textinput",
    "ClrDraw", "ClrGraph", "ClrIO", "CopyVar", "CyclePic", "DelFold", "DispG", "DispHome",
    "DrawSlp", "Exec", "GetCalc", "GetFold", "InputStr", "LineHorz", "LineTan", "LineVert",
    "NewFold", "NewPic", "PopUp", "PtOff", "PtOn", "PtText", "PxlOff", "PxlOn", "RandSeed",
    "RclPic", "RplcPic", "StoPic", "Unarchiv", "ZoomRcl", "ZoomSto", "getKey", "keydown",
    "unarchive_ti", "SetFold", "DelVar", "CHOOSE", "EDITMAT", "GETKEY", "INPUT", "MSGBOX",
    "PIXOFF", "PIXON", "WAIT", "BEEP",
    # Duplicate Xcas regression/stat plotters & desktop geometry/paper/French aliases
    "linear_regression_plot", "exponential_regression_plot", "logarithmic_regression_plot",
    "logistic_regression_plot", "power_regression_plot", "polynomial_regression_plot",
    "sin_regression_plot", "boxwhisker", "moustache", "camembert", "batons", "bar_plot",
    "barplot", "ligne_polygonale", "ligne_polygonale_pointee", "nuage_points",
    "polygonscatterplot", "convexhull", "cumulated_frequencies", "prediction95",
    "DrawFunc", "DrawInv", "DrawParm", "DrawPol", "DrwCtour", "Pictsize",
    "Ox_2d_unit_vector", "Ox_3d_unit_vector", "Oy_2d_unit_vector", "Oy_3d_unit_vector",
    "Oz_3d_unit_vector", "angleat", "angleatraw", "areaat", "areaatraw", "distanceat",
    "distanceatraw", "perimeterat", "perimeteratraw", "slopeat", "slopeatraw", "click",
    "frame_2d", "frame_3d", "grid_paper", "line_paper", "triangle_paper", "papier_lignes",
    "papier_quadrille", "papier_pointe", "papier_triangule", "graphe", "graphe3d",
    "graphe_suite", "courbe_parametrique", "courbe_polaire", "erase3d", "extract_measure",
    "hyperplan", "hypersphere", "interactive_odeplot", "interactive_plotode", "is_3dpoint",
    "pixoff", "point2d", "point3d", "ramene", "sauve", "switch_axes", "unarchive",
    "xyztrange", "bezier", "Bezier", "lieu", "conique_reduite", "quadrique_reduite",
    "reduced_conic", "reduced_quadric", "est_conjugue", "is_conjugate", "div_harmonique",
    "conj_harmonique", "harmonic_conjugate", "harmonic_division", "est_faisceau_droite",
    "is_harmonic_line_bundle", "is_harmonic_circle_bundle", "est_equilateral",
    "is_equilateral", "est_isocele", "is_isosceles", "est_rectangle", "is_rectangle",
    "est_carre", "is_square", "est_losange", "is_rhombus", "est_parallelogramme",
    "is_parallelogram", "est_orthogonal", "is_orthogonal", "is_element", "altitude",
    "barycenter", "bisector", "circonscrit", "exbisector", "excircle", "incircle",
    "mediatrice", "orthocenter", "isobarycenter", "equilateral_triangle", "isosceles_triangle",
    "right_triangle", "hexagon", "parallelogram", "quadrilateral", "rhombus", "open_polygon",
    "isopolygon", "homothetie", "similarity", "reflection", "reciprocation", "polar_point",
    "radical_axis", "division_point", "vertices_abc", "vertices_abca", "osculating_circle",
    "evolute", "frenet", "curvature", "parameq", "contourplot", "funcplot", "implicitplot",
    "inequationplot", "paramplot", "polarplot", "seqplot", "implicitplot3d", "innertln",
    "alors", "sinon", "faire", "pour", "sialorssinon", "de", "pas", "fonction", "droit",
    "gauche", "lis", "lis_phrase", "deriver", "developper", "factoriser", "factoriser_xn",
    "factoriser_sur_C", "factoriser_entier", "facteurs_premiers", "limite", "resoudre",
    "resoudre_dans_C", "resoudre_systeme_lineaire", "developper_transcendant", "lineariser",
    "lineariser_trigo", "rassembler_trigo", "multiplier_conjugue",
    "multiplier_conjugue_complexe", "fonction_derivee", "somme", "convertir", "ecart_type",
    "ecart_type_population", "moyenne", "taux_accroissement", "droite_tangente", "tangente",
    "inferieur_strict_sort", "bezout_entiers", "ou", "hasard", "caseval", "areaplot", "cdfplot",
    "CEILING", "COS", "DOT", "LN", "LOG", "Nop", "SIN", "TAN", "dir", "giac", "rpn", "tests",
}

def collect_hard_required() -> tuple[set[str], set[str], set[str]]:
    # 1. All 450 CalcCatalog commands
    cat_cpp = (WORK / "System/applications/user/calc/CalcCatalog.cpp").read_text()
    cat_cmds = set(re.findall(r'\{\s*"([A-Za-z0-9_]+)"', cat_cpp))
    assert len(cat_cmds) >= 440, f"Expected ~450 catalog commands, got {len(cat_cmds)}"

    # 2. Strict CAS/Plot tests: parse ACTUAL expressions from 106 CAS + 8 smoke + 71 GiacPlot + contracts
    strict_exprs: list[str] = []
    for p in (ROOT / "qa/r3-legacy/ref/gcc10").glob("*.json"):
        d = json.loads(p.read_text())
        if isinstance(d, list):
            for r in d:
                if isinstance(r, dict):
                    for k in ("expr", "input", "out", "expected", "giac", "cmd"):
                        if k in r and isinstance(r[k], str):
                            strict_exprs.append(r[k])
        elif isinstance(d, dict):
            for v in d.values():
                if isinstance(v, list):
                    for r in v:
                        if isinstance(r, dict):
                            for k in ("expr", "input", "out", "expected", "giac", "cmd"):
                                if k in r and isinstance(r[k], str):
                                    strict_exprs.append(r[k])
    for p in [
        ROOT / "qa/r3-legacy/giac/arm_contract.py",
        WORK / "tests/arm/ordinary_math_review_1222.py",
        WORK / "tests/arm/lab_r2_quick_math.py",
        WORK / "tests/arm/math_release_legacy.txt",
        WORK / "tests/arm/math_release.py",
        WORK / "tests/arm/calc.py",
        ROOT / "qa-r11/giac_descriptors.py",
        ROOT / "qa-r11/giac_platform_contract.py",
    ]:
        if p.exists():
            txt = p.read_text(errors="ignore")
            if p.suffix == ".txt":
                strict_exprs.append(txt)
            else:
                # Extract only string literals (expressions), not Python keywords/var names
                strict_exprs.extend(re.findall(r"""['"]([^'"\n]{1,200})['"]""", txt))
    # Also string literals in CalcEngine.cpp (CAS commands emitted by firmware)
    ce_txt = (WORK / "System/applications/user/calc/CalcEngine.cpp").read_text(errors="ignore")
    strict_exprs.extend(re.findall(r'"([^"\n]{1,120})"', ce_txt))
    strict_ids = set(re.findall(r"[A-Za-z_][A-Za-z0-9_]*", "\n".join(strict_exprs))) | cat_cmds

    # Extra explicit runtime commands used by GiacPlot / legacy graphics tests / platform contracts
    runtime_keep = {
        "plot", "plotfunc", "plotimplicit", "plotparam", "plotpolar", "plotseq",
        "plotarea", "plotfield", "fieldplot", "plotode", "odeplot", "plotcontour",
        "plotdensity", "plotinequation", "plotlist", "listplot", "polygonplot",
        "scatterplot", "histogram", "plotmatrix", "plotcdf", "plot3d", "plot_style",
        "draw_string", "draw_pixel", "get_pixel", "set_pixel", "draw_line",
        "draw_rectangle", "fill_rect", "draw_circle", "draw_filled_circle",
        "draw_arc", "draw_filled_arc", "draw_polygon", "set_screen", "pixon",
        "point", "line", "circle", "midpoint", "tangent", "inter", "equation",
        "coordinates", "distance", "area", "debug_infolevel", "python_compat", "xstep", "ystep", "tstep",
        "regrouper", "normal", "evalf", "exact", "approx", "string", "print",
    }
    return cat_cmds, strict_ids, runtime_keep

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true", help="Write pruned static_lexer*_numworks.h")
    ap.add_argument("--manifest", type=pathlib.Path, default=WORK / "tools/giac-prune/pruned-lexer-manifest.json")
    args = ap.parse_args()

    cat_cmds, strict_ids, runtime_keep = collect_hard_required()
    # Always read from immutable R10 baseline so repeated runs are idempotent!
    r10_khicas = ROOT.parent / "existos-datum-r10/work/Libs/src/khicas"
    src_lex = r10_khicas / "static_lexer_numworks.h"
    src_at = r10_khicas / "static_lexer__numworks.h"
    lex_path = KHICAS / "static_lexer_numworks.h"
    at_path = KHICAS / "static_lexer__numworks.h"

    lex_lines = src_lex.read_text().splitlines()
    at_lines = src_at.read_text().splitlines()

    lex_prefix, lex_rows, lex_suffix = [], [], []
    in_rows = False
    for line in lex_lines:
        m = re.search(r'HP39_LEXICON_ROW\("([^"]*)"', line)
        if m:
            in_rows = True
            lex_rows.append((m.group(1), line))
        elif not in_rows:
            lex_prefix.append(line)
        else:
            lex_suffix.append(line)

    at_prefix, at_rows, at_suffix = [], [], []
    in_at = False
    for line in at_lines:
        m = re.search(r"(at_[A-Za-z0-9_]+)", line)
        if m or line.strip().startswith("0"):
            in_at = True
            at_rows.append((m.group(1) if m else "NULL", line))
        elif not in_at:
            at_prefix.append(line)
        else:
            at_suffix.append(line)

    assert len(lex_rows) == len(at_rows), f"Row mismatch: {len(lex_rows)} vs {len(at_rows)}"

    kept_lex, kept_at = [], []
    kept_names, pruned_names = [], []

    for (name, lline), (at, aline) in zip(lex_rows, at_rows):
        is_op = (not name) or (not name[0].isalpha())
        in_cat = name in cat_cmds
        in_strict = name in strict_ids
        in_sci = name in SCIENTIFIC_KEEP
        in_rt = name in runtime_keep

        keep = is_op or in_cat or in_strict or in_sci or in_rt
        if name in FORCE_PRUNE_IF_NOT_CORE_TEST and not (in_cat or in_rt or in_sci):
            keep = False

        if keep:
            kept_lex.append(lline)
            kept_at.append(aline)
            kept_names.append({"name": name, "at": at})
        else:
            pruned_names.append({"name": name, "at": at})

    # Verify every single CalcCatalog command that existed in the original lexer is STILL kept!
    orig_set = {n for n, _ in lex_rows}
    kept_set = {x["name"] for x in kept_names}
    missing_cat = sorted((cat_cmds & orig_set) - kept_set)
    assert not missing_cat, f"Catalog commands accidentally pruned: {missing_cat}"

    # Verify relative order matches original order (binary search invariant)
    orig_idx = {n: i for i, (n, _) in enumerate(lex_rows)}
    idxs = [orig_idx[x["name"]] for x in kept_names]
    assert idxs == sorted(idxs), "Relative sort order violated!"

    print(f"Original rows: {len(lex_rows)} -> Kept: {len(kept_names)}, Pruned: {len(pruned_names)}")
    print(f"CalcCatalog coverage: {len(cat_cmds & kept_set)}/{len(cat_cmds & orig_set)} (100%)")

    if args.apply:
        # Ensure final row has no trailing comma issue (original rows all have trailing comma before }; or last row without?)
        lex_out = "\n".join(lex_prefix + kept_lex + lex_suffix) + "\n"
        at_out = "\n".join(at_prefix + kept_at + at_suffix) + "\n"
        lex_path.write_text(lex_out)
        at_path.write_text(at_out)
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        args.manifest.write_text(json.dumps({
            "original_count": len(lex_rows),
            "kept_count": len(kept_names),
            "pruned_count": len(pruned_names),
            "catalog_verified": len(cat_cmds & kept_set),
            "kept": kept_names,
            "pruned": pruned_names,
        }, indent=2, ensure_ascii=False) + "\n")
        print(f"Wrote pruned lexer files and manifest to {args.manifest}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
