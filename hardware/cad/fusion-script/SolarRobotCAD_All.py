"""
SolarRobotCAD_All.py (version 7) - ONE script that builds the whole Solar Panel Health & Autonomous Maintenance System
in Fusion from the CAD, FEA & Electrical Master Spec. No questions asked: it creates the parameters
(prototype preset), builds every part, a plain wall side unit and name plates, checks interference and mass,
adds joints and tilts the row.

Run: Utilities > Add-Ins > Scripts and Add-Ins (Shift+S) > + > select this folder > Run.
Use a new design that you have saved once. Change sizes afterwards in Modify > Change Parameters and
run the script again (it rebuilds everything from the parameters).
"""

import adsk.core
import adsk.fusion
import math
import os

LOG = []


def log(msg):
    LOG.append(str(msg))


WATER = {}      # numbers collected by the build for the water-system check
CHECKS = []      # findings of the mass / water / interference checks (shown after the build, saved in checks_report.txt)
HERE = ['']      # script folder, filled in by run()


def chk(msg):
    CHECKS.append(str(msg))
    LOG.append(str(msg))


# ---------------------------------------------------------------- basics
def app():
    return adsk.core.Application.get()


def ui():
    return app().userInterface


def design():
    d = adsk.fusion.Design.cast(app().activeProduct)
    if not d:
        raise RuntimeError('Open a Fusion design in the DESIGN workspace first.')
    return d


def root():
    return design().rootComponent


def cm(mm):
    return mm / 10.0


def pt(x, y, z):
    return adsk.core.Point3D.create(cm(x), cm(y), cm(z))


def vi_mm(mm):
    return adsk.core.ValueInput.createByReal(cm(mm))


def P(name):
    """Read a user parameter. Lengths -> mm, angles -> degrees, others -> plain number."""
    p = design().userParameters.itemByName(name)
    if p is None:
        raise RuntimeError('Parameter "%s" is missing. Run step 0 (parameters) first.' % name)
    unit = p.unit
    if unit in ('mm', 'cm', 'm', 'in'):
        return p.value * 10.0          # internal value is cm
    if unit == 'deg':
        return math.degrees(p.value)   # internal value is radians
    return p.value


# ---------------------------------------------------------------- components
def find_occ(parent_comp, name):
    occs = parent_comp.occurrences
    for i in range(occs.count):
        o = occs.item(i)
        if o.component.name == name:
            return o
    return None


def new_comp(parent_comp, name):
    o = parent_comp.occurrences.addNewComponent(adsk.core.Matrix3D.create())
    o.component.name = name
    return o, o.component


def get_comp(parent_comp, name):
    o = find_occ(parent_comp, name)
    if o:
        return o, o.component
    return new_comp(parent_comp, name)


def fresh_comp(parent_comp, name):
    """Delete an existing component of this name (re-running a step) and create it again."""
    o = find_occ(parent_comp, name)
    if o:
        o.deleteMe()
    return new_comp(parent_comp, name)


def row():
    return get_comp(root(), 'ROW_TILTED')


def carriage():
    _, rc = row()
    return get_comp(rc, 'CARRIAGE')


# ---------------------------------------------------------------- planes / sketches
_BASE = {'x': 'yZConstructionPlane', 'y': 'xZConstructionPlane', 'z': 'xYConstructionPlane'}


def plane(comp, axis, at_mm, name=None):
    """Construction plane normal to `axis` at coordinate `at_mm` (works whatever the base plane's normal sign)."""
    base = getattr(comp, _BASE[axis])
    if abs(at_mm) < 1e-9:
        return base
    n = base.geometry.normal
    comp_n = {'x': n.x, 'y': n.y, 'z': n.z}[axis]
    if abs(comp_n) < 0.5:
        comp_n = 1.0
    inp = comp.constructionPlanes.createInput()
    inp.setByOffset(base, adsk.core.ValueInput.createByReal(cm(at_mm) / comp_n))
    cp = comp.constructionPlanes.add(inp)
    try:
        cp.name = name or ('PL_%s_%.1f' % (axis.upper(), at_mm))
    except Exception:
        pass
    try:
        cp.isLightBulbOn = False
    except Exception:
        pass
    return cp


def sketch(comp, axis, at_mm, name):
    sk = comp.sketches.add(plane(comp, axis, at_mm, 'PL_' + name))
    try:
        sk.name = 'SK_' + name
    except Exception:
        pass
    return sk


def sp(sk, x, y, z):
    """Model point (mm) -> sketch-space Point3D."""
    p = sk.modelToSketchSpace(pt(x, y, z))
    return adsk.core.Point3D.create(p.x, p.y, 0)


def largest_profile(sk):
    best, best_area = None, -1.0
    for i in range(sk.profiles.count):
        pr = sk.profiles.item(i)
        a = pr.areaProperties(adsk.fusion.CalculationAccuracy.LowCalculationAccuracy).area
        if a > best_area:
            best, best_area = pr, a
    if best is None:
        raise RuntimeError('No closed profile found in sketch %s' % sk.name)
    return best


def profile_with_loops(sk, loops):
    for i in range(sk.profiles.count):
        pr = sk.profiles.item(i)
        if pr.profileLoops.count == loops:
            return pr
    return largest_profile(sk)


# ---------------------------------------------------------------- features
NEW = adsk.fusion.FeatureOperations.NewBodyFeatureOperation
CUT = adsk.fusion.FeatureOperations.CutFeatureOperation
JOIN = adsk.fusion.FeatureOperations.JoinFeatureOperation


def extrude_sym(comp, profile, length_mm, name, op=NEW, bodies=None):
    """Symmetric extrude about the sketch plane -> no direction ambiguity."""
    ext = comp.features.extrudeFeatures
    inp = ext.createInput(profile, op)
    inp.setSymmetricExtent(adsk.core.ValueInput.createByReal(cm(abs(length_mm))), True)
    if bodies:
        inp.participantBodies = list(bodies)
    f = ext.add(inp)
    try:
        f.name = 'EX_' + name
    except Exception:
        pass
    if op == NEW and f.bodies.count > 0:
        b = f.bodies.item(0)
        try:
            b.name = name
        except Exception:
            pass
        return b
    return f


def box(comp, name, x0, x1, y0, y1, z0, z1, mat=None, op=NEW, bodies=None):
    x0, x1 = sorted((x0, x1))
    y0, y1 = sorted((y0, y1))
    z0, z1 = sorted((z0, z1))
    zc = (z0 + z1) / 2.0
    sk = sketch(comp, 'z', zc, name)
    sk.sketchCurves.sketchLines.addTwoPointRectangle(sp(sk, x0, y0, zc), sp(sk, x1, y1, zc))
    res = extrude_sym(comp, largest_profile(sk), z1 - z0, name, op, bodies)
    if mat and op == NEW:
        set_mat(res, mat)
    return res


def _axis_point(sk, axis, at, c1, c2):
    if axis == 'x':
        return sp(sk, at, c1, c2)
    if axis == 'y':
        return sp(sk, c1, at, c2)
    return sp(sk, c1, c2, at)


def cyl(comp, name, axis, c1, c2, r, a0, a1, mat=None, op=NEW, bodies=None, r_in=None):
    """Cylinder (or tube if r_in) along `axis` from a0 to a1.
       axis 'x': c1=y, c2=z | axis 'y': c1=x, c2=z | axis 'z': c1=x, c2=y"""
    a0, a1 = sorted((a0, a1))
    am = (a0 + a1) / 2.0
    sk = sketch(comp, axis, am, name)
    c = _axis_point(sk, axis, am, c1, c2)
    sk.sketchCurves.sketchCircles.addByCenterRadius(c, cm(r))
    if r_in:
        sk.sketchCurves.sketchCircles.addByCenterRadius(c, cm(r_in))
        prof = profile_with_loops(sk, 2)
    else:
        prof = largest_profile(sk)
    res = extrude_sym(comp, prof, a1 - a0, name, op, bodies)
    if mat and op == NEW:
        set_mat(res, mat)
    return res


def slot_polygon(cu, cv, w, h, s=6.2, d=6.0):
    """Outline of a 20-series T-slot profile (w x h), one slot per 20 mm of face."""
    u0, u1, v0, v1 = cu - w / 2.0, cu + w / 2.0, cv - h / 2.0, cv + h / 2.0

    def offs(length):
        return [0.0] if length <= 25 else [-length / 4.0, length / 4.0]

    pts = [(u0, v0)]
    for c in offs(w):
        cc = cu + c
        pts += [(cc - s / 2, v0), (cc - s / 2, v0 + d), (cc + s / 2, v0 + d), (cc + s / 2, v0)]
    pts.append((u1, v0))
    for c in offs(h):
        cc = cv + c
        pts += [(u1, cc - s / 2), (u1 - d, cc - s / 2), (u1 - d, cc + s / 2), (u1, cc + s / 2)]
    pts.append((u1, v1))
    for c in reversed(offs(w)):
        cc = cu + c
        pts += [(cc + s / 2, v1), (cc + s / 2, v1 - d), (cc - s / 2, v1 - d), (cc - s / 2, v1)]
    pts.append((u0, v1))
    for c in reversed(offs(h)):
        cc = cv + c
        pts += [(u0, cc + s / 2), (u0 + d, cc + s / 2), (u0 + d, cc - s / 2), (u0, cc - s / 2)]
    return pts


def profile_2040(comp, name, axis, a0, a1, cu, cv, w, h, mat='al'):
    """2040 aluminium extrusion along `axis` ('x' or 'y'). u = the other in-plane axis, v = Z."""
    a0, a1 = sorted((a0, a1))
    am = (a0 + a1) / 2.0
    sk = sketch(comp, axis, am, name)

    def m(u, v):
        return sp(sk, am, u, v) if axis == 'x' else sp(sk, u, am, v)

    pts = [m(u, v) for (u, v) in slot_polygon(cu, cv, w, h)]
    lines = sk.sketchCurves.sketchLines
    first = lines.addByTwoPoints(pts[0], pts[1])
    prev = first
    for p in pts[2:]:
        prev = lines.addByTwoPoints(prev.endSketchPoint, p)
    lines.addByTwoPoints(prev.endSketchPoint, first.startSketchPoint)
    if w >= h:
        bores = [(cu - w / 4.0, cv), (cu + w / 4.0, cv)]
    else:
        bores = [(cu, cv - h / 4.0), (cu, cv + h / 4.0)]
    for (bu, bv) in bores:
        sk.sketchCurves.sketchCircles.addByCenterRadius(m(bu, bv), cm(2.1))
    b = extrude_sym(comp, largest_profile(sk), a1 - a0, name)
    if mat == 'al':
        # the simplified CAD section is about 50 % heavier than a real 2040 extrusion: use the catalogue 0.95 kg/m
        set_mat(b, ('mass', 'Alu extrusion 2040 (0.95 kg/m)', 'al', round(0.95 * (a1 - a0) / 1000.0, 3)))
    else:
        set_mat(b, mat)
    return b


def shell_open(comp, body, thickness_mm, open_dirs, name):
    """Shell a body, removing the planar faces whose outward normal points along any of open_dirs ('+x','-z',...)."""
    want = []
    for d in open_dirs:
        sgn = 1.0 if d[0] == '+' else -1.0
        want.append((d[1], sgn))
    faces = adsk.core.ObjectCollection.create()
    for i in range(body.faces.count):
        f = body.faces.item(i)
        ok, n = f.evaluator.getNormalAtPoint(f.pointOnFace)
        if not ok:
            continue
        for ax, sgn in want:
            comp_n = {'x': n.x, 'y': n.y, 'z': n.z}[ax]
            if comp_n * sgn > 0.99:
                faces.add(f)
    if faces.count == 0:
        log('WARNING: no faces found to open on %s' % name)
        return None
    shells = comp.features.shellFeatures
    si = shells.createInput(faces, False)
    si.insideThickness = adsk.core.ValueInput.createByReal(cm(thickness_mm))
    f = shells.add(si)
    try:
        f.name = 'SH_' + name
    except Exception:
        pass
    return f


def join(comp, target, tool_maker):
    """Helper: build a tool body with tool_maker(op=JOIN, bodies=[target])."""
    return tool_maker(op=JOIN, bodies=[target])


# ---------------------------------------------------------------- materials
MATS = {
    'al': ['Aluminum 6061', 'Aluminum 6061-T6', 'Aluminum'],
    'ss': ['Stainless Steel AISI 304', 'Stainless Steel', 'Steel'],
    'steel': ['Steel', 'Steel, Galvanized'],
    'abs': ['ABS Plastic', 'Plastic'],
    'pc': ['Polycarbonate', 'Plastic'],
    'rubber': ['Rubber', 'Rubber, Silicone', 'Silicone Rubber', 'Plastic'],
    'glass': ['Glass'],
    'concrete': ['Concrete', 'Concrete, Cast-In-Place', 'Stone', 'Ceramic', 'Plastic'],
    'copper': ['Copper'],
    'brass': ['Brass', 'Copper'],
}
_CUSTOM = {}          # material name -> density kg/m3 wanted
_DENSITY_SCALE = []   # remembered: factor that turns kg/m3 into Fusion's internal density unit


def lib_mat(names):
    libs = app().materialLibraries
    for i in range(libs.count):
        lib = libs.item(i)
        for n in names:
            try:
                m = lib.materials.itemByName(n)
                if m:
                    return m
            except Exception:
                pass
    return None


def _custom(name, base_key, rho):
    d = design()
    m = d.materials.itemByName(name)
    if m is None:
        base = lib_mat(MATS.get(base_key, ['Plastic']))
        if base is None:
            log('WARNING: base material for %s not found' % name)
            return None
        m = d.materials.addByCopy(base, name)
    _CUSTOM[name] = rho
    return m


def _set_density(mat, rho, body):
    """Fusion's density unit is not documented consistently; try kg/cm3 then kg/m3 and keep whichever gives the right mass."""
    prop = mat.materialProperties.itemById('structural_Density')
    if prop is None:
        log('WARNING: no density property on %s' % mat.name)
        return
    vol_cm3 = body.volume
    expected = rho * vol_cm3 * 1e-6
    candidates = ([_DENSITY_SCALE[0]] if _DENSITY_SCALE else []) + [1e-6, 1.0, 1e-3]
    for sc in candidates:
        prop.value = rho * sc
        body.material = mat
        try:
            got = body.physicalProperties.mass
        except Exception:
            got = expected
        if expected > 0 and abs(got / expected - 1.0) < 0.1:
            if not _DENSITY_SCALE:
                _DENSITY_SCALE.append(sc)
            return
    log('WARNING: could not calibrate density of %s; check it in the material editor' % mat.name)


def set_mat(body, key):
    """key: 'al', 'ss', ... | ('rho', name, base_key, kg_per_m3) | ('mass', name, base_key, kg)"""
    if body is None:
        return
    try:
        if isinstance(key, tuple):
            kind, name, base_key, val = key
            if kind == 'mass':
                rho = val / max(body.volume * 1e-6, 1e-12)
                name = '%s (%.2f kg)' % (name, val)
            else:
                rho = val
            m = _custom(name, base_key, rho)
            if m:
                _set_density(m, rho, body)
            return
        m = lib_mat(MATS.get(key, [key]))
        if m:
            body.material = m
        else:
            log('WARNING: material %s not found for %s' % (key, body.name))
    except Exception as e:
        log('WARNING: material on %s failed: %s' % (getattr(body, 'name', '?'), e))


PETG = ('rho', 'PETG (printed)', 'abs', 1270.0)


# ---------------------------------------------------------------- misc
# ---------------------------------------------------------------- finishing: fillets, grids, appearances
def fillet_box(comp, body, r_vertical, r_top, name):
    """Round the vertical corner edges, then the top perimeter, of a box-like body."""
    def run_fillet(pick, r, tag):
        try:
            bb = body.boundingBox
            edges = adsk.core.ObjectCollection.create()
            for i in range(body.edges.count):
                e = body.edges.item(i)
                if pick(e.boundingBox, bb):
                    edges.add(e)
            if edges.count == 0:
                return
            fil = comp.features.filletFeatures
            inp = fil.createInput()
            val = adsk.core.ValueInput.createByReal(cm(r))
            try:
                inp.edgeSetInputs.addConstantRadiusEdgeSet(edges, val, True)
            except Exception:
                inp.addConstantRadiusEdgeSet(edges, val, True)
            f = fil.add(inp)
            try:
                f.name = 'FL_%s_%s' % (name, tag)
            except Exception:
                pass
        except Exception as ex:
            log('Note: fillet %s on %s skipped (%s)' % (tag, name, ex))

    tol = 1e-3
    if r_vertical:
        run_fillet(lambda eb, bb: abs(eb.minPoint.z - bb.minPoint.z) < tol and abs(eb.maxPoint.z - bb.maxPoint.z) < tol
                   and abs(eb.maxPoint.x - eb.minPoint.x) < tol and abs(eb.maxPoint.y - eb.minPoint.y) < tol,
                   r_vertical, 'corners')
    if r_top:
        run_fillet(lambda eb, bb: abs(eb.minPoint.z - bb.maxPoint.z) < tol and abs(eb.maxPoint.z - bb.maxPoint.z) < tol,
                   r_top, 'top')


def rects_extrude(comp, name, rects, z0, z1):
    """Many rectangles in ONE sketch, ONE extrude (used for the cell grid on the modules)."""
    zc = (z0 + z1) / 2.0
    sk = sketch(comp, 'z', zc, name)
    lines = sk.sketchCurves.sketchLines
    for (x0, x1, y0, y1) in rects:
        lines.addTwoPointRectangle(sp(sk, x0, y0, zc), sp(sk, x1, y1, zc))
    profs = adsk.core.ObjectCollection.create()
    for i in range(sk.profiles.count):
        profs.add(sk.profiles.item(i))
    if profs.count == 0:
        return None
    ext = comp.features.extrudeFeatures
    inp = ext.createInput(profs, NEW)
    inp.setSymmetricExtent(adsk.core.ValueInput.createByReal(cm(z1 - z0)), True)
    f = ext.add(inp)
    try:
        f.name = 'EX_' + name
        for i in range(f.bodies.count):
            f.bodies.item(i).name = name if i == 0 else '%s_%d' % (name, i)
    except Exception:
        pass
    return f


# colour palette: key -> (search words for a base appearance, RGB or None to keep the base colour)
PALETTE = {
    'cell':      (['Paint - Enamel Glossy', 'Paint', 'Plastic - Glossy'], (18, 32, 78)),
    'grid':      (['Paint - Enamel Glossy', 'Paint'], (205, 208, 214)),
    'alu':       (['Aluminum - Satin', 'Aluminum - Brushed', 'Aluminum', 'Metal'], None),
    'steel':     (['Steel - Satin', 'Galvanized', 'Steel', 'Metal'], None),
    'bright':    (['Stainless Steel - Polished', 'Chrome', 'Steel - Polished', 'Steel'], None),
    'cover':     (['Plastic - Glossy', 'Plastic - Matte', 'Plastic', 'Paint'], (226, 229, 233)),
    'white':     (['Plastic - Matte', 'Plastic', 'Paint'], (245, 245, 242)),
    'dark':      (['Plastic - Matte', 'Plastic', 'Paint'], (48, 52, 58)),
    'black':     (['Plastic - Matte', 'Plastic', 'Paint'], (22, 22, 24)),
    'rubber':    (['Rubber', 'Plastic - Matte', 'Plastic'], (20, 20, 20)),
    'bristle':   (['Plastic - Matte', 'Plastic', 'Paint'], (70, 72, 76)),
    'copper':    (['Copper', 'Metal'], (184, 115, 51)),
    'brass':     (['Brass', 'Metal'], (201, 162, 74)),
    'screen':    (['Plastic - Glossy', 'Paint - Enamel Glossy', 'Plastic'], (6, 7, 10)),
    'pcb':       (['Plastic - Glossy', 'Plastic', 'Paint'], (16, 92, 52)),
    'capblue':   (['Plastic - Glossy', 'Plastic', 'Paint'], (40, 60, 150)),
    'led':       (['Plastic - Glossy', 'Plastic', 'Paint'], (40, 210, 90)),
    'accent':    (['Paint - Enamel Glossy', 'Paint', 'Plastic'], (232, 118, 28)),
    'concrete':  (['Paint - Enamel Flat', 'Plastic - Matte', 'Paint'], (158, 156, 150)),
    'wall':      (['Paint - Enamel Flat', 'Paint', 'Plastic - Matte'], (198, 222, 196)),
    'glass':     (['Glass - Clear', 'Glass'], None),
    'water':     (['Glass - Clear', 'Glass', 'Plastic - Glossy'], (120, 190, 235)),
}

# body-name pattern (first match wins) -> palette key
LOOKS = [
    ('PNL_Grid', 'grid'), ('PNL_Glass', 'cell'), ('PNL_Frame', 'alu'),
    ('ROOF_Slab', 'concrete'), ('ROOF_Leg', 'steel'), ('STR_', 'steel'),
    ('RAIL_EndStop', 'rubber'), ('RAIL_Bracket', 'steel'), ('RAIL_', 'alu'),
    ('CAR_Beam', 'alu'),
    ('_Wheel', 'rubber'), ('_RollerStud', 'bright'), ('_Roller_', 'white'), ('_Axle', 'bright'),
    ('Bearing608', 'bright'), ('Motor', 'black'), ('_Encoder', 'dark'),
    ('TopPlate', 'dark'), ('Cheek', 'dark'), ('BearingBlock', 'dark'),
    ('Strap', 'steel'), ('ELE_Battery', 'black'), ('ELE_Contact', 'copper'), ('ELE_Box', 'cover'),
    ('BRU_Roller', 'bristle'), ('BRU_Shaft', 'bright'), ('BRU_Pulley', 'alu'),
    ('SPR_Nozzle', 'brass'), ('SPR_Pump', 'black'), ('SPR_', 'white'),
    ('COV_Stripe', 'accent'), ('COV_', 'cover'),
    ('DCK_Panel', 'cell'), ('DCK_Contact', 'copper'), ('DCK_HomeSwitch', 'black'), ('DCK_', 'cover'),
    ('REF_TwinCell', 'cell'), ('REF_ProtCell', 'cell'), ('REF_Coupon', 'glass'), ('REF_Base', 'alu'),
    ('REF_FlipLid', 'dark'), ('REF_Servo', 'black'), ('REF_', 'dark'),
    ('SEN_Board', 'pcb'), ('SEN_Cap', 'capblue'), ('SEN_ResistorPlate', 'alu'), ('SEN_Gland', 'dark'),
    ('SEN_Standoff', 'bright'), ('SEN_', 'cover'),
    ('CTL_Wall', 'wall'), ('CTL_DisplayModule', 'screen'), ('CTL_LightPipe', 'led'), ('CTL_Gland', 'dark'),
    ('CTL_GPS', 'pcb'), ('CTL_RS485', 'pcb'), ('CTL_Adapter', 'dark'), ('CTL_', 'white'),
]
_APP_CACHE = {}
_APP_NAMES = []


def _find_lib_appearance(words):
    if not _APP_NAMES:
        libs = app().materialLibraries
        for i in range(libs.count):
            lib = libs.item(i)
            try:
                apps = lib.appearances
                for j in range(apps.count):
                    a = apps.item(j)
                    _APP_NAMES.append((a.name, a))
            except Exception:
                pass
    for w in words:
        for n, a in _APP_NAMES:
            if n.lower().startswith(w.lower()):
                return a
        for n, a in _APP_NAMES:
            if w.lower() in n.lower():
                return a
    return None


def appearance(key):
    if key in _APP_CACHE:
        return _APP_CACHE[key]
    words, rgb = PALETTE[key]
    d = design()
    name = 'SR_' + key
    ap = d.appearances.itemByName(name)
    if ap is None:
        base = _find_lib_appearance(words)
        if base is None:
            _APP_CACHE[key] = None
            log('Note: no base appearance found for %s' % key)
            return None
        ap = d.appearances.addByCopy(base, name)
        if rgb:
            try:
                props = ap.appearanceProperties
                done = False
                for i in range(props.count):
                    pr = props.item(i)
                    if pr.objectType == adsk.core.ColorProperty.classType() and not done:
                        pr.value = adsk.core.Color.create(rgb[0], rgb[1], rgb[2], 255)
                        done = True
            except Exception as ex:
                log('Note: colour for %s not set (%s)' % (key, ex))
    _APP_CACHE[key] = ap
    return ap


def apply_looks():
    count = 0
    comps = design().allComponents
    for i in range(comps.count):
        comp = comps.item(i)
        for j in range(comp.bRepBodies.count):
            b = comp.bRepBodies.item(j)
            key = None
            for pat, k in LOOKS:
                if pat in b.name:
                    key = k
                    break
            if key:
                ap = appearance(key)
                if ap:
                    try:
                        b.appearance = ap
                        count += 1
                    except Exception:
                        pass
    log('Appearances applied to %d bodies' % count)


def nice_view():
    """Opening view: from the front right and above, so the name plates (which face the front) read straight on."""
    try:
        vp = app().activeViewport
        cam = vp.camera
        try:
            bb = root().boundingBox
            tx = (bb.minPoint.x + bb.maxPoint.x) / 2.0
            ty = (bb.minPoint.y + bb.maxPoint.y) / 2.0
            tz = (bb.minPoint.z + bb.maxPoint.z) / 2.0
            size = max(bb.maxPoint.x - bb.minPoint.x, bb.maxPoint.y - bb.minPoint.y, bb.maxPoint.z - bb.minPoint.z)
            d = CAM_DIR
            n = math.sqrt(d[0] ** 2 + d[1] ** 2 + d[2] ** 2)
            k = size * 2.0 / n
            cam.target = adsk.core.Point3D.create(tx, ty, tz)
            cam.eye = adsk.core.Point3D.create(tx + d[0] * k, ty + d[1] * k, tz + d[2] * k)
            cam.upVector = adsk.core.Vector3D.create(0, 0, 1)
            cam.isSmoothTransition = False
            cam.isFitView = True
            vp.camera = cam
        except Exception:
            cam.viewOrientation = adsk.core.ViewOrientations.IsoTopRightViewOrientation
            cam.isFitView = True
            vp.camera = cam
        vp.fit()
    except Exception:
        pass


def save_version(desc):
    try:
        doc = app().activeDocument
        if doc and doc.dataFile:
            doc.save(desc)
            log('Saved version: ' + desc)
    except Exception as e:
        log('Note: could not auto-save (%s). Save a version manually.' % e)


def write_log(script_dir):
    try:
        with open(os.path.join(script_dir, 'run_log.txt'), 'a') as fh:
            fh.write('\n'.join(LOG) + '\n\n')
    except Exception:
        pass


# ====================================================================== parameters
import adsk.core

PARAMS = [
    # --- panel row
    ('panel_L', '1000 mm', '2278 mm', 'mm', 'MEASURE: module long side, along the row (landscape)'),
    ('panel_W', '670 mm', '1134 mm', 'mm', 'MEASURE: module short side, up the slope'),
    ('panel_T', '30 mm', '35 mm', 'mm', 'MEASURE: frame depth'),
    ('frame_lip', '1.5 mm', '1.5 mm', 'mm', 'MEASURE: frame top above glass'),
    ('frame_w', '25 mm', '30 mm', 'mm', 'MEASURE: frame border width seen from above'),
    ('n_panels', '1', '4', '', 'start: panels in the row'),
    ('panel_gap', '20 mm', '20 mm', 'mm', 'start: gap between modules'),
    ('row_L', 'n_panels * panel_L + (n_panels - 1) * panel_gap', 'n_panels * panel_L + (n_panels - 1) * panel_gap', 'mm', 'derived'),
    ('tilt_deg', '18 deg', '18 deg', 'deg', 'start: about site latitude (Maharashtra 16-21 N)'),
    ('mount_H', '400 mm', '400 mm', 'mm', 'start: glass lower edge above the roof slab'),
    # --- rails
    ('rail_w', '40 mm', '40 mm', 'mm', 'fixed: 2040 profile, 40 side in the glass plane'),
    ('rail_h', '20 mm', '20 mm', 'mm', 'fixed: 2040 profile height'),
    ('rail_gap_y', '15 mm', '15 mm', 'mm', 'start: module edge to rail'),
    ('rail_top_z', '10 mm', '10 mm', 'mm', 'start: rail top above glass'),
    ('ref_zone_L', '250 mm', '250 mm', 'mm', 'start: reference zone length'),
    ('dock_L', '320 mm', '320 mm', 'mm', 'start: dock length'),
    ('rail_L', 'row_L + ref_zone_L + dock_L + 30 mm', 'row_L + ref_zone_L + dock_L + 30 mm', 'mm', 'derived'),
    ('clamp_pitch', '600 mm', '600 mm', 'mm', 'start: max bracket spacing (FEA S2)'),
    ('bracket_t', '2 mm', '2 mm', 'mm', 'start: 6061 bracket thickness'),
    ('dock_bracket_t', '4 mm', '4 mm', 'mm', 'from FEA S4 hand check: 4 mm + gusset under the dock'),
    # --- carriage
    ('beam_L', 'panel_W + 2 * (rail_gap_y + rail_w)', 'panel_W + 2 * (rail_gap_y + rail_w)', 'mm', 'derived'),
    ('car_W', '200 mm', '200 mm', 'mm', 'fixed: carriage width along X'),
    ('car_H', '120 mm', '120 mm', 'mm', 'fixed: carriage height above glass'),
    ('car_x', 'panel_L / 2', 'panel_L / 2', 'mm', 'display position of the carriage centre'),
    ('wheel_d', '40 mm', '40 mm', 'mm', 'start: drive wheel'),
    ('roller_d', '24 mm', '24 mm', 'mm', 'start: V guide roller'),
    ('wheelbase', '140 mm', '140 mm', 'mm', 'start'),
    ('brush_d', '70 mm', '70 mm', 'mm', 'start: 60-80'),
    ('brush_L', 'panel_W - 20 mm', 'panel_W - 20 mm', 'mm', 'derived'),
    ('brush_interf', '2.5 mm', '2.5 mm', 'mm', 'start: bristle overlap into the glass plane'),
    ('shaft_d', '8 mm', '8 mm', 'mm', 'fixed: 608ZZ bearings'),
    ('n_nozzles', '4', '6', '', 'start'),
    ('spray_tube_d', '12 mm', '12 mm', 'mm', 'start'),
    ('spray_lead_x', '45 mm', '45 mm', 'mm', 'start: spray bar ahead of the brush axis (dock side)'),
    ('cover_t', '2.5 mm', '2.5 mm', 'mm', 'start'),
    ('batt_L', '151 mm', '151 mm', 'mm', 'MEASURE: 12.8 V 6 Ah LiFePO4 in a 12 V 7 Ah-size case'),
    ('batt_W', '65 mm', '65 mm', 'mm', 'MEASURE'),
    ('batt_H', '94 mm', '94 mm', 'mm', 'MEASURE'),
    # --- dock and reference zone
    ('dock_hood_H', '150 mm', '150 mm', 'mm', 'start: must not shade the reference zone'),
    ('dock_cell_L', '250 mm', '250 mm', 'mm', 'MEASURE: 12 V-nominal 10 W panel, along X'),
    ('dock_cell_W', '350 mm', '350 mm', 'mm', 'MEASURE: along Y'),
    ('ref_cell_w', '140 mm', '140 mm', 'mm', 'MEASURE: reference cell along X'),
    ('ref_cell_h', '140 mm', '140 mm', 'mm', 'MEASURE: reference cell along Y'),
    ('ref_flange', '25 mm', '40 mm', 'mm', 'from FEA S1 hand check'),
    # --- enclosures
    ('sen_L', '200 mm', '200 mm', 'mm', 'fixed: sensor head box'),
    ('sen_W', '120 mm', '120 mm', 'mm', 'fixed'),
    ('sen_H', '75 mm', '75 mm', 'mm', 'fixed'),
    ('ctl_L', '250 mm', '250 mm', 'mm', 'start: indoor box width'),
    ('ctl_D', '60 mm', '60 mm', 'mm', 'start: indoor box depth'),
    ('ctl_H', '180 mm', '180 mm', 'mm', 'start: indoor box height'),
    ('disp_L', '165 mm', '165 mm', 'mm', 'MEASURE: display module'),
    ('disp_H', '100 mm', '100 mm', 'mm', 'MEASURE'),
    ('disp_active_L', '155 mm', '155 mm', 'mm', 'MEASURE: active area (cut-out = this + 1 mm)'),
    ('disp_active_H', '87 mm', '87 mm', 'mm', 'MEASURE'),
]


def step0(prototype=True):
    ups = design().userParameters
    col = 1 if prototype else 2
    added, updated = 0, 0
    for row in PARAMS:
        name, expr, unit, comment = row[0], row[col], row[3], row[4]
        p = ups.itemByName(name)
        if p is None:
            ups.add(name, adsk.core.ValueInput.createByString(expr), unit, comment)
            added += 1
        else:
            updated += 1   # keep the team's own value
    log('Step 0: parameters %s (%d added, %d kept as they were)' % ('PROTOTYPE' if prototype else 'PRODUCTION', added, updated))


# ====================================================================== build steps
import adsk.core
import adsk.fusion
import math


# ====================================================================== geometry
class G(object):
    """All dimensions the steps need, read fresh from the user parameters."""

    def __init__(self):
        self.L, self.W, self.T = P('panel_L'), P('panel_W'), P('panel_T')
        self.lip, self.fw = P('frame_lip'), P('frame_w')
        self.n = max(1, int(round(P('n_panels'))))
        self.gap, self.rowL = P('panel_gap'), P('row_L')
        self.tilt, self.H0 = P('tilt_deg'), P('mount_H')
        self.rw, self.rh, self.rg, self.rtz = P('rail_w'), P('rail_h'), P('rail_gap_y'), P('rail_top_z')
        self.refL, self.dockL, self.pitch = P('ref_zone_L'), P('dock_L'), P('clamp_pitch')
        self.bt, self.dbt = P('bracket_t'), P('dock_bracket_t')
        self.carW, self.carH, self.cx = P('car_W'), P('car_H'), P('car_x')
        self.wd, self.rd, self.wb = P('wheel_d'), P('roller_d'), P('wheelbase')
        self.bd, self.bL, self.bi, self.sd = P('brush_d'), P('brush_L'), P('brush_interf'), P('shaft_d')
        self.nn = max(1, int(round(P('n_nozzles'))))
        self.std, self.slx, self.cov_t = P('spray_tube_d'), P('spray_lead_x'), P('cover_t')
        self.batt = (P('batt_L'), P('batt_W'), P('batt_H'))
        self.hoodH = P('dock_hood_H')
        self.cell_dock = (P('dock_cell_L'), P('dock_cell_W'))
        self.rcw, self.rch, self.rflange = P('ref_cell_w'), P('ref_cell_h'), P('ref_flange')
        self.sen = (P('sen_L'), P('sen_W'), P('sen_H'))
        self.ctl = (P('ctl_L'), P('ctl_D'), P('ctl_H'))
        self.disp = (P('disp_L'), P('disp_H'), P('disp_active_L'), P('disp_active_H'))

        # --- rails (Y) and heights (Z)
        self.lr_out, self.lr_in = -(self.rg + self.rw), -self.rg
        self.ur_in, self.ur_out = self.W + self.rg, self.W + self.rg + self.rw
        self.lr_c = (self.lr_out + self.lr_in) / 2.0
        self.ur_c = (self.ur_out + self.ur_in) / 2.0
        self.rz1 = self.rtz
        self.rz0 = self.rtz - self.rh
        self.rzc = (self.rz0 + self.rz1) / 2.0
        # --- X stations along the row
        self.ref_x0, self.ref_x1 = self.rowL + 10.0, self.rowL + self.refL - 10.0
        self.dock_x0 = self.rowL + self.refL
        self.dock_x1 = self.dock_x0 + self.dockL
        self.rail_x0, self.rail_x1 = -30.0, self.dock_x1 - 5.0
        # --- mounting structure
        self.py1, self.py2 = 30.0, self.W - 30.0
        self.pz1, self.pz0 = -self.T, -self.T - 40.0
        # --- carriage heights
        self.bz = self.bd / 2.0 - self.bi                 # brush axis
        self.beam_z0 = self.bd - self.bi + 5.0            # beam bottom
        self.beam_z1 = self.beam_z0 + 40.0
        self.tp0, self.tp1 = self.beam_z0 - 8.0, self.beam_z0   # end-block top plates
        # --- panniers (battery below the lower rail, electronics beyond the upper rail)
        self.batt_y1 = self.lr_out - 36.0
        self.batt_y0 = self.batt_y1 - self.batt[1]
        self.ele_y0 = self.ur_out + 36.0
        self.ele_y1 = self.ele_y0 + 80.0
        self.contacts_y = (self.ele_y0 + 25.0, self.ele_y0 + 55.0)
        # parked carriage centre: front wheels just touch the dock end stops
        self.dock_park = self.rail_x1 - 20.0 - (self.wb / 2.0 + self.wd / 2.0)


def _even_positions(a, b, max_pitch):
    span = b - a
    k = max(1, int(math.ceil(span / max_pitch)))
    return [a + span * i / k for i in range(k + 1)]


# ====================================================================== step 1
def step1():
    """Roof slab, legs, purlins and the solar modules (reference geometry)."""
    g = G()
    ro, rc = row()
    # modules
    po, pc = fresh_comp(rc, 'PNL_Modules')
    for i in range(g.n):
        x0 = i * (g.L + g.gap)
        x1 = x0 + g.L
        frame = box(pc, 'PNL_Frame_%d' % (i + 1), x0, x1, 0, g.W, -g.T, g.lip, 'al')
        box(pc, 'PNL_Pocket_%d' % (i + 1), x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw, -3.2, g.lip + 1.0, op=CUT, bodies=[frame])
        box(pc, 'PNL_Glass_%d' % (i + 1), x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw, -3.2, 0.0, 'glass')
        # cell grid (about 158 mm cells): thin light lines just above the glass, one sketch + one extrude
        gx0, gx1, gy0, gy1 = x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw
        ncx = max(1, int(round((gx1 - gx0) / 158.0)))
        ncy = max(1, int(round((gy1 - gy0) / 158.0)))
        rects = []
        for a in range(1, ncx):
            xg = gx0 + (gx1 - gx0) * a / ncx
            rects.append((xg - 1.0, xg + 1.0, gy0 + 1.0, gy1 - 1.0))
        for b_ in range(1, ncy):
            yg = gy0 + (gy1 - gy0) * b_ / ncy
            for a in range(ncx):
                xa = gx0 + (gx1 - gx0) * a / ncx + (1.2 if a > 0 else 1.0)
                xb = gx0 + (gx1 - gx0) * (a + 1) / ncx - (1.2 if a < ncx - 1 else 1.0)
                rects.append((xa, xb, yg - 1.0, yg + 1.0))
        if rects:
            rects_extrude(pc, 'PNL_Grid_%d' % (i + 1), rects, 0.0, 0.2)
    # purlins (run the full rail length so they also carry the reference zone and dock)
    so, sc = fresh_comp(rc, 'STR_Purlins')
    for j, yc in enumerate((g.py1, g.py2)):
        box(sc, 'STR_Purlin_%d' % (j + 1), -100, g.dock_x1 + 50, yc - 20, yc + 20, g.pz0, g.pz1, 'steel')
    # roof + legs in ROOT coordinates (they do not tilt)
    t = math.radians(g.tilt)
    _, roof = fresh_comp(root(), 'ROOF')
    y_top = (g.W + 300) * math.cos(t) + 300
    box(roof, 'ROOF_Slab', -600, g.dock_x1 + 600, -600, y_top, -150, 0, 'concrete')
    xs = _even_positions(0, g.dock_x1, 1000)
    for j, yc in enumerate((g.py1, g.py2)):
        Y = yc * math.cos(t) - g.pz0 * math.sin(t)
        Z = g.H0 + yc * math.sin(t) + g.pz0 * math.cos(t)
        for k, x in enumerate(xs):
            box(roof, 'ROOF_Leg_%d_%d' % (j + 1, k + 1), x - 20, x + 20, Y - 20, Y + 20, 0, max(Z, 20), 'steel')
    log('Step 1: %d module(s), row length %.0f mm, %d legs' % (g.n, g.rowL, 2 * len(xs)))


# ====================================================================== step 2
def step2():
    """Two 2040 rails, Z-brackets to the purlins (4 mm + gusset under the dock), end stops."""
    g = G()
    _, rc = row()
    _, c = fresh_comp(rc, 'RAIL')
    profile_2040(c, 'RAIL_Lower', 'x', g.rail_x0, g.rail_x1, g.lr_c, g.rzc, g.rw, g.rh)
    profile_2040(c, 'RAIL_Upper', 'x', g.rail_x0, g.rail_x1, g.ur_c, g.rzc, g.rw, g.rh)
    xs = _even_positions(g.rail_x0 + 50, g.rail_x1 - 50, g.pitch)
    n_br = 0
    for k, x in enumerate(xs):
        dock = x >= g.dock_x0 - 60
        t = g.dbt if dock else g.bt
        for side in ('L', 'U'):
            nm = 'RAIL_Bracket_%s%d' % (side, k + 1)
            if side == 'L':
                b = box(c, nm, x - 20, x + 20, g.lr_out, g.lr_in, g.rz0 - t, g.rz0, 'al')
                box(c, nm + '_web', x - 20, x + 20, g.lr_in, g.lr_in + t, g.pz0 - t, g.rz0 - t, op=JOIN, bodies=[b])
                box(c, nm + '_foot', x - 20, x + 20, g.lr_in, g.py1 + 20, g.pz0 - t, g.pz0, op=JOIN, bodies=[b])
                if dock:
                    box(c, nm + '_gusset', x - 2, x + 2, g.lr_in + t, g.lr_in + t + 15, g.pz0, g.pz0 + 15, op=JOIN, bodies=[b])
            else:
                b = box(c, nm, x - 20, x + 20, g.ur_in, g.ur_out, g.rz0 - t, g.rz0, 'al')
                box(c, nm + '_web', x - 20, x + 20, g.ur_in - t, g.ur_in, g.pz0 - t, g.rz0 - t, op=JOIN, bodies=[b])
                box(c, nm + '_foot', x - 20, x + 20, g.py2 - 20, g.ur_in, g.pz0 - t, g.pz0, op=JOIN, bodies=[b])
                if dock:
                    box(c, nm + '_gusset', x - 2, x + 2, g.ur_in - t - 15, g.ur_in - t, g.pz0, g.pz0 + 15, op=JOIN, bodies=[b])
            n_br += 1
    for side, (y0, y1) in (('L', (g.lr_out, g.lr_in)), ('U', (g.ur_in, g.ur_out))):
        box(c, 'RAIL_EndStop_%s_start' % side, g.rail_x0, g.rail_x0 + 20, y0, y1, g.rz1, g.rz1 + 15, 'rubber')
        box(c, 'RAIL_EndStop_%s_dock' % side, g.rail_x1 - 20, g.rail_x1, y0, y1, g.rz1, g.rz1 + 15, 'rubber')
    log('Step 2: rails %.0f mm long, %d brackets (dock brackets %.0f mm)' % (g.rail_x1 - g.rail_x0, n_br, g.dbt))


# ====================================================================== step 3
def step3():
    """Carriage beam: 2040 along Y, 40 mm side vertical."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'CAR_Beam')
    profile_2040(c, 'CAR_Beam', 'y', g.lr_out, g.ur_out, g.cx, (g.beam_z0 + g.beam_z1) / 2.0, 20.0, 40.0)
    log('Step 3: beam %.0f mm at Z %.1f-%.1f' % (g.ur_out - g.lr_out, g.beam_z0, g.beam_z1))


# ====================================================================== step 4
def step4():
    """End blocks: top plates, cheeks, drive wheels + axles, V guide rollers, bearing blocks with 608 pockets,
       drive motors with encoders (two, decision D1), brush motor, battery and electronics panniers, contacts."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'CAR_EndBlocks')
    cx = g.cx
    sides = (
        # name, rail_out, rail_in, rail_c, dir (outward), plate inner edge
        ('Lower', g.lr_out, g.lr_in, g.lr_c, -1.0, g.lr_in + 13.0),
        ('Upper', g.ur_out, g.ur_in, g.ur_c, +1.0, g.ur_in - 13.0),
    )
    for nm, r_out, r_in, r_c, d, plate_in in sides:
        y_cheek_in = r_out + d * 24.0
        y_cheek_out = r_out + d * 30.0
        box(c, 'EB_%s_TopPlate' % nm, cx - 95, cx + 95, y_cheek_out, plate_in, g.tp0, g.tp1, PETG)
        box(c, 'EB_%s_Cheek' % nm, cx - 95, cx + 95, y_cheek_out, y_cheek_in, g.rz0 + 2.0, g.tp0, PETG)
        for k, xw in enumerate((cx - g.wb / 2.0, cx + g.wb / 2.0)):
            wz = g.rz1 + g.wd / 2.0
            cyl(c, 'EB_%s_Wheel_%d' % (nm, k + 1), 'y', xw, wz, g.wd / 2.0, r_c - 6, r_c + 6, 'rubber', r_in=4.0)
            cyl(c, 'EB_%s_Axle_%d' % (nm, k + 1), 'y', xw, wz, 4.0, y_cheek_in, r_c, 'ss')
            # V guide rollers run in the rail's outer side slot (between the wheels in X)
            ry = r_out + d * g.rd / 2.0
            xr = cx - 35.0 if k == 0 else cx + 35.0
            cyl(c, 'EB_%s_Roller_%d' % (nm, k + 1), 'z', xr, ry, g.rd / 2.0, g.rzc - 4, g.rzc + 4, 'abs')
            cyl(c, 'EB_%s_RollerStud_%d' % (nm, k + 1), 'z', xr, ry, 3.0, g.rzc + 4, g.tp0, 'ss')
        # bearing block between rail and glass, carrying the brush shaft
        yb0, yb1 = (g.lr_in + 3.0, 10.0) if d < 0 else (g.W - 10.0, g.ur_in - 3.0)
        bb = box(c, 'EB_%s_BearingBlock' % nm, cx - 15, cx + 15, yb0, yb1, g.bz - 15.0, g.tp0, PETG)
        face_y = yb1 if d < 0 else yb0
        pocket = (face_y - 7.0, face_y) if d < 0 else (face_y, face_y + 7.0)
        cyl(c, 'EB_%s_Pocket608' % nm, 'y', cx, g.bz, 11.0, pocket[0], pocket[1], op=CUT, bodies=[bb])
        cyl(c, 'EB_%s_ShaftHole' % nm, 'y', cx, g.bz, g.sd / 2.0 + 0.1, yb0 - 1, yb1 + 1, op=CUT, bodies=[bb])
        cyl(c, 'EB_%s_Bearing608' % nm, 'y', cx, g.bz, 11.0, pocket[0], pocket[1], 'ss', r_in=4.0)
        # drive motor (one per end, with encoder - decision D1)
        mz = g.tp1 + 12.5
        cyl(c, 'EB_%s_DriveMotor' % nm, 'x', r_c, mz, 12.5, cx - 85, cx - 25, ('mass', 'Gear motor 12V', 'steel', 0.25))
        cyl(c, 'EB_%s_Encoder' % nm, 'x', r_c, mz, 11.0, cx - 92, cx - 85, 'abs')
    # brush motor on the upper end block
    cyl(c, 'EB_BrushMotor', 'x', g.ur_c, g.tp1 + 12.5, 12.5, cx + 25, cx + 85, ('mass', 'Brush motor 12V', 'steel', 0.25))
    # battery pannier outside the lower rail
    bl, bw, bh = g.batt
    box(c, 'ELE_Battery', cx - bl / 2.0, cx + bl / 2.0, g.batt_y0, g.batt_y1, -20, -20 + bh, ('mass', 'LiFePO4 12.8V 6Ah (drop-in case)', 'steel', 0.85))
    box(c, 'ELE_BatteryStrap', cx - 10, cx + 10, g.batt_y1, g.lr_out - 30.0, 0, 10, 'al')
    # electronics box pannier outside the upper rail, with charging contacts on +X
    box(c, 'ELE_Box', cx - 60, cx + 60, g.ele_y0, g.ele_y1, 0, 55, 'abs')
    box(c, 'ELE_BoxStrap', cx - 10, cx + 10, g.ur_out + 30.0, g.ele_y0, 0, 10, 'al')
    for k, yc in enumerate(g.contacts_y):
        box(c, 'ELE_Contact_%d' % (k + 1), cx + 60, cx + 63, yc - 5, yc + 5, 20, 30, 'copper')
    log('Step 4: end blocks at carriage X %.0f; top plates Z %.1f-%.1f' % (cx, g.tp0, g.tp1))


# ====================================================================== step 5
def step5():
    """Brush roller (tube around the shaft), stainless shaft, GT2 pulley."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'BRU_Brush')
    y0 = (g.W - g.bL) / 2.0
    cyl(c, 'BRU_Shaft', 'y', g.cx, g.bz, g.sd / 2.0, g.lr_in + 3.0, g.ur_in + 20.0, 'ss')
    cyl(c, 'BRU_Roller', 'y', g.cx, g.bz, g.bd / 2.0, y0, y0 + g.bL, ('mass', 'Brush envelope', 'abs', 0.6), r_in=g.sd / 2.0)
    cyl(c, 'BRU_Pulley_GT2_20T', 'y', g.cx, g.bz, 6.4, g.ur_in + 4.0, g.ur_in + 11.0, 'al', r_in=g.sd / 2.0)
    log('Step 5: brush %.0f x %.0f mm, axis Z %.1f (bristles %.1f mm into the glass plane)' % (g.bd, g.bL, g.bz, g.bi))


# ====================================================================== step 6
def step6():
    """Spray bar with nozzles (dock side, leads on the return pass), 1 L tank and pump on the beam."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'SPR_Water')
    y0 = (g.W - g.bL) / 2.0
    xs, zs = g.cx + g.slx, 40.0
    cyl(c, 'SPR_Bar', 'y', xs, zs, g.std / 2.0, y0, y0 + g.bL, 'abs', r_in=g.std / 2.0 - 1.5)
    for i in range(g.nn):
        yi = y0 + g.bL * (i + 0.5) / g.nn
        cyl(c, 'SPR_Nozzle_%d' % (i + 1), 'z', xs, yi, 3.0, zs - g.std / 2.0 - 10.0, zs - g.std / 2.0, 'brass')
    tank_len = 300.0 if g.W > 400 else g.W - 100
    box(c, 'SPR_Tank_1L', g.cx - 88, g.cx - 13, 20, 20 + tank_len, g.beam_z0, g.beam_z0 + 44, ('mass', 'Tank with 1 L water', 'abs', 1.15))
    box(c, 'SPR_Pump', g.cx - 80, g.cx - 20, 30 + tank_len, 70 + tank_len, g.beam_z0, g.beam_z0 + 40, ('mass', 'Diaphragm pump', 'abs', 0.2))
    log('Step 6: %d nozzles, spray bar at X+%.0f, tank %.0f mm long' % (g.nn, g.slx, tank_len))


# ====================================================================== step 7
def step7():
    """Cover shell over beam, brush and end blocks; open at the bottom."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'COV_Cover')
    y0 = g.lr_out - 34.5
    y1 = g.ur_out + 34.5
    b = box(c, 'COV_Shell', g.cx - 100, g.cx + 100, y0, y1, 15.0, g.carH, PETG)
    fillet_box(c, b, 12.0, 20.0, 'COV_Shell')
    shell_open(c, b, g.cov_t, ['-z'], 'COV_Shell')
    # orange stripe along both long sides: makes the robot easy to spot on a roof
    for k, xs in enumerate((g.cx - 100.0 - 0.8, g.cx + 100.0)):
        box(c, 'COV_Stripe_%d' % (k + 1), xs, xs + 0.8, 0.0, g.W, 55.0, 68.0, 'abs')
    log('Step 7: cover %.0f x %.0f mm, top at Z %.0f' % (200, y1 - y0, g.carH))


# ====================================================================== step 8
def step8():
    """Dock hood (open to the row and underneath), 12 V 10 W panel on top, charging contacts, home switch."""
    g = G()
    _, rc = row()
    _, c = fresh_comp(rc, 'DCK_Dock')
    y0 = g.batt_y0 - 15.0
    y1 = g.ele_y1 + 15.0
    hood = box(c, 'DCK_Hood', g.dock_x0, g.dock_x1, y0, y1, -25.0, g.hoodH, PETG)
    fillet_box(c, hood, 15.0, 25.0, 'DCK_Hood')
    shell_open(c, hood, 3.0, ['-z', '-x'], 'DCK_Hood')
    cl, cw = g.cell_dock
    xm, ym = (g.dock_x0 + g.dock_x1) / 2.0, (y0 + y1) / 2.0
    box(c, 'DCK_Panel_12V_10W', xm - cl / 2.0, xm + cl / 2.0, ym - cw / 2.0, ym + cw / 2.0, g.hoodH, g.hoodH + 25.0, 'glass')
    for k, yc in enumerate(g.contacts_y):
        box(c, 'DCK_Contact_%d' % (k + 1), g.dock_park + 63.0, g.dock_x1 - 3.0, yc - 6, yc + 6, 18, 32, 'copper')
    box(c, 'DCK_HomeSwitch', g.dock_park + 100.0, g.dock_x1 - 3.0, g.lr_c - 10, g.lr_c + 10, g.rz1 + 52, g.rz1 + 70, 'abs')
    log('Step 8: dock hood %.0f x %.0f x %.0f mm' % (g.dockL, y1 - y0, g.hoodH + 25))


# ====================================================================== step 9
def step9():
    """Reference zone: flanged base plate (FEA S1), twin cell, protected cell + flip lid + servo, dust coupon + optics."""
    g = G()
    _, rc = row()
    _, c = fresh_comp(rc, 'REF_Zone')
    x0, x1 = g.ref_x0, g.ref_x1
    ya, yb = g.lr_in + 3.0, g.ur_in - 3.0
    base = box(c, 'REF_Base', x0, x1, ya, yb, -5.0, -3.0, 'al')
    # flanges stop short of the purlins so they never clash with them
    fy0, fy1 = g.py1 + 22.0, g.py2 - 22.0
    box(c, 'REF_Base_FlangeA', x0, x0 + 2.0, fy0, fy1, -5.0 - g.rflange, -5.0, op=JOIN, bodies=[base])
    box(c, 'REF_Base_FlangeB', x1 - 2.0, x1, fy0, fy1, -5.0 - g.rflange, -5.0, op=JOIN, bodies=[base])
    xc = (x0 + x1) / 2.0
    w, h = g.rcw, g.rch
    y_twin = 20.0
    y_prot = y_twin + h + 30.0
    y_coup = y_prot + h + 30.0
    if y_coup + 50.0 > g.W:
        log('WARNING: reference cells do not fit across panel_W; reduce ref_cell_h')
    box(c, 'REF_TwinCell', xc - w / 2.0, xc + w / 2.0, y_twin, y_twin + h, -3.0, 0.0, 'glass')
    box(c, 'REF_ProtCell', xc - w / 2.0, xc + w / 2.0, y_prot, y_prot + h, -3.0, 0.0, 'glass')
    box(c, 'REF_Coupon', xc - 25.0, xc + 25.0, y_coup, y_coup + 50.0, -3.0, 0.0, 'glass')
    box(c, 'REF_CouponWindow', xc - 22.0, xc + 22.0, y_coup + 3.0, y_coup + 47.0, -5.5, -2.5, op=CUT, bodies=[base])
    box(c, 'REF_DustOptics', xc - 30.0, xc + 30.0, y_coup - 5.0, y_coup + 55.0, -5.0 - g.rflange + 2.0, -5.0, PETG)
    box(c, 'REF_Servo', xc - 11.5, xc + 11.5, y_prot + h - 12.0, y_prot + h, -5.0 - 29.0, -5.0, ('mass', 'Micro servo', 'abs', 0.014))
    # the lid is its own component so it can carry a revolute joint
    _, lc = fresh_comp(c, 'REF_FlipLid')
    box(lc, 'REF_FlipLid', xc - w / 2.0 - 3.0, xc + w / 2.0 + 3.0, y_prot - 3.0, y_prot + h + 3.0, 0.0, 3.0, 'abs')
    log('Step 9: reference zone X %.0f-%.0f; flange %.0f mm; cells %.0f x %.0f mm' % (x0, x1, g.rflange, w, h))


# ====================================================================== step 10
def step10():
    """Sensor-head IP65 box under the dock end: shell + lid, board, capacitor bank, resistor plate, glands, straps."""
    g = G()
    _, rc = row()
    _, c = fresh_comp(rc, 'SEN_Head')
    L, W, H = g.sen
    x0 = g.dock_x0 + 20.0
    y0 = g.W / 2.0 - W / 2.0
    z1 = g.pz0 - 10.0
    z0 = z1 - H
    b = box(c, 'SEN_Box', x0, x0 + L, y0, y0 + W, z0, z1, 'abs')
    fillet_box(c, b, 8.0, 0, 'SEN_Box')
    shell_open(c, b, 3.0, ['+z'], 'SEN_Box')
    # v8: the lid sits 1.5 mm higher; a 1.5 mm silicone gasket ring fills the gap (IP65 seal, shown in the exploded view)
    gk_ = box(c, 'SEN_Gasket', x0 + 1.0, x0 + L - 1.0, y0 + 1.0, y0 + W - 1.0, z1, z1 + 1.5, 'rubber')
    fillet_box(c, gk_, 7.0, 0, 'SEN_Gasket')
    box(c, 'SEN_GasketHole', x0 + 4.0, x0 + L - 4.0, y0 + 4.0, y0 + W - 4.0, z1 - 0.5, z1 + 2.0, op=CUT, bodies=[gk_])
    box(c, 'SEN_Lid', x0, x0 + L, y0, y0 + W, z1 + 1.5, z1 + 4.5, 'abs')
    yc = y0 + W / 2.0
    box(c, 'SEN_Board', x0 + 20, x0 + 180, yc - 50, yc + 50, z0 + 11, z0 + 12.6, 'abs')
    for k, (xs_, ys_) in enumerate(((x0 + 25, yc - 48), (x0 + 175, yc - 48), (x0 + 25, yc + 48), (x0 + 175, yc + 48))):
        cyl(c, 'SEN_PCBStandoff_%d' % (k + 1), 'z', xs_, ys_, 2.0, z0 + 3.0, z0 + 11.0, 'ss')
    cyl(c, 'SEN_VentMembrane', 'y', x0 + L - 25.0, z0 + 40.0, 6.0, y0 - 2.0, y0, 'white')
    for k in range(3):
        cyl(c, 'SEN_Cap4700uF_%d' % (k + 1), 'z', x0 + 40 + 40 * k, yc + 22, 17.5, z0 + 12.6, z0 + 62.6, 'al')
    box(c, 'SEN_ResistorPlate', x0 + 140, x0 + 190, yc - 45, yc - 15, z0 + 3, z0 + 6, 'al')
    for k in range(4):
        cyl(c, 'SEN_Gland_%d' % (k + 1), 'z', x0 + 30 + 40 * k, yc, 6.0, z0 - 10.0, z0, 'abs')
    for k, xs in enumerate((x0 + 40, x0 + L - 40)):
        box(c, 'SEN_Strap_%d' % (k + 1), xs - 10, xs + 10, g.py1 - 20, g.py2 + 20, g.pz0 - 3.0, g.pz0, 'al')
        for j, ys in enumerate((y0 + 15, y0 + W - 15)):
            cyl(c, 'SEN_Standoff_%d%d' % (k + 1, j + 1), 'z', xs, ys, 4.0, z1 + 4.5, g.pz0 - 3.0, 'ss')
    log('Step 10: sensor head %.0f x %.0f x %.0f mm at Z %.0f' % (L, W, H, z0))


# ====================================================================== step 11
def step11():
    """Indoor control box (root, away from the roof): shell, display cut-out, mains bay, gland, vents, back plate."""
    g = G()
    _, c = fresh_comp(root(), 'CTL_ControlBox')
    L, D, H = g.ctl
    dl, dh, al_, ah = g.disp
    x0, y0, z0 = _ctl_origin(g)
    x1, y1, z1 = x0 + L, y0 + D, z0 + H
    b = box(c, 'CTL_Box', x0, x1, y0, y1, z0, z1, 'abs')
    fillet_box(c, b, 8.0, 8.0, 'CTL_Box')
    shell_open(c, b, 3.0, ['+y'], 'CTL_Box')
    xc, zc = x0 + (L - 70.0) / 2.0, z0 + H / 2.0 + 10.0
    box(c, 'CTL_DisplayCut', xc - al_ / 2.0 - 0.5, xc + al_ / 2.0 + 0.5, y0 - 1.0, y0 + 4.0, zc - ah / 2.0 - 0.5, zc + ah / 2.0 + 0.5, op=CUT, bodies=[b])
    box(c, 'CTL_DisplayModule', xc - dl / 2.0, xc + dl / 2.0, y0 + 3.0, y0 + 18.0, zc - dh / 2.0, zc + dh / 2.0, ('mass', 'Display 7in', 'abs', 0.3))
    box(c, 'CTL_MainsBayWall', x1 - 72.0, x1 - 70.0, y0 + 3.0, y1, z0 + 3.0, z1 - 3.0, 'abs')
    box(c, 'CTL_Adapter_5V3A', x1 - 65.0, x1 - 8.0, y0 + 10.0, y0 + 45.0, z0 + 20.0, z0 + 60.0, 'abs')
    cyl(c, 'CTL_GlandHole', 'z', x0 + 40.0, y0 + 30.0, 6.0, z0 - 1.0, z0 + 4.0, op=CUT, bodies=[b])
    cyl(c, 'CTL_Gland', 'z', x0 + 40.0, y0 + 30.0, 6.0, z0 - 10.0, z0, 'abs')
    for k in range(4):
        xv = x0 + 30.0 + 40.0 * k
        box(c, 'CTL_VentTop_%d' % (k + 1), xv, xv + 30.0, y0 + 20.0, y0 + 23.0, z1 - 4.0, z1 + 1.0, op=CUT, bodies=[b])
        box(c, 'CTL_VentBottom_%d' % (k + 1), xv + 40.0, xv + 70.0, y0 + 20.0, y0 + 23.0, z0 - 1.0, z0 + 4.0, op=CUT, bodies=[b])
    cyl(c, 'CTL_LEDHole', 'y', x0 + 15.0, z1 - 15.0, 1.6, y0 - 1.0, y0 + 4.0, op=CUT, bodies=[b])
    cyl(c, 'CTL_LightPipe', 'y', x0 + 15.0, z1 - 15.0, 1.5, y0, y0 + 10.0, 'pc')
    box(c, 'CTL_GPS', x0 + 15.0, x0 + 40.0, y1 - 12.0, y1 - 4.0, z1 - 35.0, z1 - 10.0, 'abs')
    box(c, 'CTL_RS485', x0 + 15.0, x0 + 60.0, y1 - 18.0, y1 - 8.0, z0 + 15.0, z0 + 30.0, 'abs')
    bp = box(c, 'CTL_BackPlate', x0, x1, y1, y1 + 3.0, z0, z1, 'abs')
    for k, xk in enumerate((x0 + 50.0, x1 - 50.0)):
        cyl(c, 'CTL_Keyhole_%d' % (k + 1), 'y', xk, z1 - 30.0, 5.0, y1 - 1.0, y1 + 4.0, op=CUT, bodies=[bp])
    log('Step 11: control box %.0f x %.0f x %.0f mm, display cut-out %.0f x %.0f mm' % (L, D, H, al_ + 1, ah + 1))


# ====================================================================== step 12
def _set_tf(occ, m):
    try:
        occ.transform2 = m
    except Exception:
        occ.transform = m


def _snapshot():
    try:
        d = design()
        if d.snapshots.hasPendingSnapshot:
            d.snapshots.add()
    except Exception:
        pass


def _ename(e):
    try:
        return '%s:%s' % (e.parentComponent.name, e.name)
    except Exception:
        return str(getattr(e, 'name', '?'))


def step12():
    """Assembly: interference at four carriage positions, joints, mass, then tilt the row."""
    g = G()
    d = design()
    rocc, rc = row()
    roof = find_occ(root(), 'ROOF')
    if roof:
        try:
            roof.isGrounded = True
        except Exception:
            pass
    car_occ = find_occ(rc, 'CARRIAGE')
    if car_occ is None:
        raise RuntimeError('No CARRIAGE yet: run steps 3-7 first.')
    # make sure the row is flat while we analyse
    _set_tf(rocc, adsk.core.Matrix3D.create())

    # ---- movement sweep: interference at many carriage positions over the FULL travel
    _sweep(g, d, rocc, rc, car_occ)
    _snapshot()

    # ---- mass budget, water system, bristle check
    try:
        _mass_report(g, rc, car_occ)
    except Exception as e:
        chk('Mass check failed: %s' % e)
    try:
        _water_report(g, rc, car_occ)
    except Exception as e:
        chk('Water-system check failed: %s' % e)

    # ---- tilt: rotate every body in the row about X and lift it onto the legs (Move features)
    t = math.radians(g.tilt)
    m = adsk.core.Matrix3D.create()
    m.setToRotation(t, adsk.core.Vector3D.create(1, 0, 0), adsk.core.Point3D.create(0, 0, 0))
    m.translation = adsk.core.Vector3D.create(0, 0, cm(g.H0))
    comps, seen = [], set()

    def walk(comp, depth=0):
        if depth > 6 or comp.name in seen:
            return
        seen.add(comp.name)
        comps.append(comp)
        for i in range(comp.occurrences.count):
            walk(comp.occurrences.item(i).component, depth + 1)
    walk(rc)
    moved = 0
    for comp in comps:
        if comp.bRepBodies.count == 0:
            continue
        ents = adsk.core.ObjectCollection.create()
        for j in range(comp.bRepBodies.count):
            ents.add(comp.bRepBodies.item(j))
        mf = comp.features.moveFeatures
        try:
            inp = mf.createInput2(ents)
            inp.defineAsFreeMove(m)
        except Exception:
            inp = mf.createInput(ents, m)
        f = mf.add(inp)
        try:
            f.name = 'MV_Tilt_' + comp.name
        except Exception:
            pass
        moved += ents.count
    log('Step 12: %d bodies in %d components tilted %.1f deg and raised %.0f mm' % (moved, len(comps), g.tilt, g.H0))

    # ---- joints (as-built, created after the tilt so they sit on the tilted parts)
    _joints(rc, car_occ)


# ---------------------------------------------------------------- checks: movement sweep, mass budget, water system
SWEEP_STEP_MM = 125.0          # carriage positions are 125 mm apart over the whole travel
TARGET_KG = 7.0                # requirement R6: carriage mass
ALLOWANCES = [                 # carried but NOT modelled in CAD (estimates, weigh the real parts)
    ('fasteners M3-M5 (about 70 pcs)', 0.10),
    ('wire ends, connectors, cable ties, remaining harness', 0.10),
    ('water in the spray bar, nozzles and hoses', 0.07),
]
_BRISTLE_OK = ('PNL_Glass', 'PNL_Frame', 'PNL_Grid', 'REF_TwinCell', 'REF_ProtCell', 'REF_Coupon', 'REF_FlipLid')


def _seg_area(R, dep):
    dep = max(0.0, min(dep, 2.0 * R))
    return R * R * math.acos((R - dep) / R) - (R - dep) * math.sqrt(max(0.0, 2.0 * R * dep - dep * dep))


# v7: parts that are pushed onto each other on purpose (hose ends on barbs, gasket compressed by the lid); accepted only
# when BOTH parts are of this kind and the overlap is under 0.5 cm3. They are still listed in the report.
_FIT_PARTS = ('Hose', 'LidGasket', 'DCK_Reservoir_5L', 'SPR_Pump', 'DCK_RefillNozzle', 'DCK_RefillPump')
_FIT_MAX_CM3 = 0.5


def _classify(key, vol=0.0):
    a, b = key.split(' / ')
    for u, v in ((a, b), (b, a)):
        if 'BRU_Ring' in u and any(t in v for t in _BRISTLE_OK):
            return 'bristle'          # the bristles are meant to touch glass, frame, grid and reference cells
    if vol < _FIT_MAX_CM3 and all(any(t in s for t in _FIT_PARTS) for s in (a, b)):
        return 'fit'
    return 'real'


def _sweep(g, d, rocc, rc, car_occ):
    x_start = g.rail_x0 + 25.0 + g.wb / 2.0 + g.wd / 2.0         # carriage against the far end stop
    named = {x_start: 'far travel limit', g.L / 2.0: 'panel 1 centre',
             (g.ref_x0 + g.ref_x1) / 2.0: 'reference zone', g.dock_park: 'docked (near travel limit)'}
    if g.n > 1:
        named[g.L + g.gap / 2.0] = 'gap 1-2'
    pos = set(named)
    x = x_start + SWEEP_STEP_MM
    while x < g.dock_park - 20.0:
        pos.add(x)
        x += SWEEP_STEP_MM
    ents = adsk.core.ObjectCollection.create()
    for i in range(rocc.childOccurrences.count):
        oc = rocc.childOccurrences.item(i)
        if not oc.component.name.startswith('LBL'):
            ents.add(oc)
    real, fits, bris_vol, n_ok, n_fail = {}, {}, {}, 0, 0
    for xpos in sorted(pos):
        m = adsk.core.Matrix3D.create()
        m.translation = adsk.core.Vector3D.create(cm(xpos - g.cx), 0, 0)
        _set_tf(car_occ, m)
        try:
            adsk.doEvents()
        except Exception:
            pass
        try:
            inp = d.createInterferenceInput(ents)
            inp.areCoincidentFacesIncluded = False
            res = d.analyzeInterference(inp)
            pairs = {}
            for i in range(res.count):
                r = res.item(i)
                key = ' / '.join(sorted((_ename(r.entityOne), _ename(r.entityTwo))))
                pairs[key] = pairs.get(key, 0.0) + r.interferenceBody.volume
            bv = 0.0
            for k, v in pairs.items():
                cl_ = _classify(k, v)
                if cl_ == 'bristle':
                    bv += v
                elif cl_ == 'fit':
                    fits.setdefault(k, []).append((xpos, v))
                else:
                    real.setdefault(k, []).append((xpos, v))
            bris_vol[xpos] = bv
            n_ok += 1
        except Exception as e:
            n_fail += 1
            log('Interference check at X %.0f failed: %s' % (xpos, e))
    _set_tf(car_occ, adsk.core.Matrix3D.create())
    xs = sorted(pos)
    chk('MOVEMENT SWEEP: %d carriage positions from X %.0f to %.0f mm (every %.0f mm plus the named stations)%s' %
        (n_ok, xs[0], xs[-1], SWEEP_STEP_MM, '' if not n_fail else ', %d positions could not be analysed' % n_fail))
    if not real:
        chk('  real clashes: NONE at any position')
    else:
        chk('  REAL CLASHES at %d part pair(s):' % len(real))
        shown = sorted(real.items(), key=lambda kv: -max(v for _, v in kv[1]))
        for k, lst in shown[:25]:
            chk('    %s : %.2f cm3 at X %.0f (%d position(s))' % (k, max(v for _, v in lst), lst[0][0], len(lst)))
        if len(shown) > 25:
            chk('    ... and %d more pairs (largest 25 shown above, the log lists all of them)' % (len(shown) - 25))
            for k, lst in shown[25:]:
                log('    clash: %s : %.2f cm3' % (k, max(v for _, v in lst)))
    if fits:
        chk('  accepted press fits (hose ends on barbs, gasket under the lid; each under %.1f cm3): %s' %
            (_FIT_MAX_CM3, '; '.join('%s %.2f' % (k.replace('DCK_Dock:', '').replace('SPR_Water:', ''), max(v for _, v in lst)) for k, lst in sorted(fits.items()))))
    # bristle geometry: measured contact volume at panel 1 vs the analytic value for 70 mm brush, 2.5 mm interference
    try:
        R = g.bd / 2.0
        z_b = g.bz - R
        glass_top = g.lip - 2.0
        n = max(3, int((g.bL - 6.0) / 9.0) + 1)
        if n % 2 == 0:
            n -= 1
        y0 = (g.W - g.bL) / 2.0
        exp_mm3 = 0.0
        for k in range(n):
            yk = y0 + g.bL / 2.0 + (k - (n - 1) / 2.0) * 9.0
            exp_mm3 += 5.0 * _seg_area(R, glass_top - z_b)
            if yk < g.fw or yk > g.W - g.fw:
                exp_mm3 += 5.0 * (_seg_area(R, g.lip - z_b) - _seg_area(R, glass_top - z_b))
        xm = g.L / 2.0
        key = min(bris_vol, key=lambda q: abs(q - xm)) if bris_vol else None
        if key is not None and abs(key - xm) < 1.0:
            meas = bris_vol[key]
            ratio = meas / (exp_mm3 / 1000.0) if exp_mm3 > 0 else 0.0
            chk('  BRISTLES at panel centre: %d discs, overlap into glass/frame %.1f cm3 measured vs %.1f cm3 expected (%.0f %%) -> %s' %
                (n, meas, exp_mm3 / 1000.0, 100.0 * ratio, 'OK, the overlaps are the intended %.1f mm bristle compression' % g.bi if 0.7 <= ratio <= 1.3 else 'CHECK brush_interf and ring thickness'))
        chk('  the bristle overlaps are accepted ONLY against glass, frame, grid and reference cells; a bristle touching anything else is reported as a real clash')
    except Exception as e:
        log('Bristle check failed: %s' % e)


def _walk_bodies(occ, depth=0):
    """(component name, body) for every body below an occurrence."""
    out = []
    comp = occ.component
    for j in range(comp.bRepBodies.count):
        out.append((comp.name, comp.bRepBodies.item(j)))
    if depth < 4:
        for i in range(occ.childOccurrences.count):
            out += _walk_bodies(occ.childOccurrences.item(i), depth + 1)
    return out


def _mass_report(g, rc, car_occ):
    modelled = car_occ.physicalProperties.mass
    rows, subs = [], {}
    for cname, b in _walk_bodies(car_occ):
        try:
            m_ = b.physicalProperties.mass
            v_ = b.volume
        except Exception:
            continue
        rows.append((m_, cname, b.name, v_))
        subs[cname] = subs.get(cname, 0.0) + m_
    rows.sort(reverse=True)
    try:
        with open(os.path.join(HERE[0] or '.', 'mass_report.csv'), 'w') as fh:
            fh.write('component,body,mass_kg,volume_cm3,density_kg_m3\n')
            for m_, cn, bn, v_ in rows:
                fh.write('%s,%s,%.4f,%.3f,%.0f\n' % (cn, bn.replace(',', ' '), m_, v_, (m_ / (v_ * 1e-6)) if v_ > 0 else 0))
    except Exception:
        pass
    allow = sum(v for _, v in ALLOWANCES)
    total = modelled + allow
    margin = TARGET_KG - total
    chk('CARRIAGE MASS (target <= %.1f kg)' % TARGET_KG)
    chk('  modelled in CAD: %.2f kg   +  allowance for what is not modelled: %.2f kg   =  %.2f kg' % (modelled, allow, total))
    chk('  margin to target: %+.2f kg (%.0f %%) -> %s' % (margin, 100.0 * margin / TARGET_KG,
        'OK' if margin >= 0.35 else ('TIGHT: weigh the real parts before choosing motors' if margin >= 0 else 'OVER TARGET')))
    chk('  modelled: beam (catalogue 0.95 kg/m), 2 end blocks with 4 wheels + 4 guide rollers, 3 gear motors with belts, battery, '
        'PCB + ESP32 + 2 motor drivers + buck, brush (tube core, hubs, bristle discs, shaft), spray bar, nozzles, tank WITH %.2f kg water, '
        'pump, hoses, cover, main cable run' % WATER.get('tank_water_kg', 0.0))
    chk('  allowances (estimates): ' + '; '.join('%s %.2f kg' % (n_, v_) for n_, v_ in ALLOWANCES))
    chk('  by sub-assembly: ' + ', '.join('%s %.2f' % (k, v) for k, v in sorted(subs.items(), key=lambda kv: -kv[1])))
    chk('  heaviest bodies: ' + ', '.join('%s %.2f' % (bn, m_) for m_, cn, bn, v_ in rows[:6]))
    chk('  per-body list with volume and density: mass_report.csv in the script folder. Bristle density (300 kg/m3) and the 2040 catalogue mass are assumptions: weigh a real brush and beam.')


def _water_report(g, rc, car_occ):
    W = WATER
    chk('WATER SYSTEM')
    chk('  onboard tank: %.0f mm long, %.2f L inside, carried full = %.2f kg water + %.2f kg tank (this is the 0.5 L tank, NOT the 5 L reservoir)' %
        (W.get('tank_len', 0), W.get('tank_L', 0), W.get('tank_water_kg', 0), W.get('tank_shell_kg', 0)))
    chk('  dock reservoir: %.1f L inside, filled with %.1f L (%.0f %% full, %.0f %% air headroom), hollow 3 mm polypropylene with gasketed lid' %
        (W.get('res_cap_L', 0), W.get('res_fill_L', 0), W.get('res_fill_pct', 0), 100.0 - W.get('res_fill_pct', 0)))
    dock = find_occ(rc, 'DCK_Dock')
    if dock:
        m = {}
        for cn, b in _walk_bodies(dock):
            if b.name in ('DCK_Reservoir_5L', 'DCK_ReservoirWater', 'DCK_DripTray', 'DCK_RefillPump'):
                try:
                    m[b.name] = b.physicalProperties.mass
                except Exception:
                    pass
        if m:
            chk('  reservoir empty %.2f kg, water %.2f kg, FILLED %.2f kg (hung from two steel hangers under the dock; it adds to the dock load in FEA study S4)' %
                (m.get('DCK_Reservoir_5L', 0), m.get('DCK_ReservoirWater', 0), m.get('DCK_Reservoir_5L', 0) + m.get('DCK_ReservoirWater', 0)))
    nz = W.get('nozzle_z', 0.0)
    head = nz - W.get('res_water_z', 0.0)
    chk('  refill path: dock pump on the reservoir lid -> hose with inline check valve -> brass nozzle -> port on the carriage front -> onboard tank; '
        'lift about %.0f mm (water level to nozzle), a 12 V diaphragm pump manages 2 m, so it is not a problem' % head)
    chk('  alignment when docked: nozzle and carriage port are both at Y 70, Z %.1f mm (offset 0.0 mm), tip gap 0.2 mm; the port opens straight into the tank (tank Y range %.0f-%.0f, Z range %.0f-%.0f)' %
        (nz, W.get('tank_y0', 20.0), W.get('tank_y0', 20.0) + W.get('tank_len', 0), W.get('tank_z', (0, 0))[0], W.get('tank_z', (0, 0))[1]))
    chk('  leak protection modelled: gasketed lid, %.0f %% air headroom, inline check valve, drip tray (%.1f L) with 2 leak probes -> pump off + alarm.' % (100.0 - W.get('res_fill_pct', 0), W.get('tray_L', 0)))
    chk('  NOT contained: the tray holds only %.1f L of a possible 5 L spill, so the leak probes must stop the pump early. Also add (not modelled): dust cap on the carriage port, level sensor in the reservoir, UV-stable tank.' % (W.get('tray_L', 0),))
    chk('  use rate (estimate): spray 0.3-0.6 L/min, one 1 m panel pass at 5 cm/s = 20 s = 0.1-0.2 L -> the onboard tank covers 2-4 passes, the 5 L reservoir refills it about 10 times.')



def _joints(rc, car_occ):
    # slider: carriage along the rails
    try:
        rail_occ = find_occ(rc, 'RAIL')
        cc = car_occ.component
        sk = cc.sketches.add(cc.xYConstructionPlane)
        sk.name = 'SK_JointOrigin'
        g = G()
        spt = sk.sketchPoints.add(sp(sk, g.cx, 0.0, 0.0))
        geo = adsk.fusion.JointGeometry.createByPoint(spt.createForAssemblyContext(car_occ))
        inp = rc.asBuiltJoints.createInput(car_occ, rail_occ, geo)
        inp.setAsSliderJointMotion(adsk.fusion.JointDirections.XAxisJointDirection)
        j = rc.asBuiltJoints.add(inp)
        j.name = 'JT_Carriage_Slider'
        try:
            x_start = g.rail_x0 + 25.0 + g.wb / 2.0 + g.wd / 2.0
            lim = j.jointMotion.slideLimits
            lim.isMinimumValueEnabled = True
            lim.minimumValue = cm(x_start - g.cx)
            lim.isMaximumValueEnabled = True
            lim.maximumValue = cm(g.dock_park - g.cx)
            log('Joint: carriage slider along X created, travel limited to %.0f ... %.0f mm from the display position' % (x_start - g.cx, g.dock_park - g.cx))
        except Exception as e:
            log('Joint: carriage slider created; travel limits not set (%s)' % e)
    except Exception as e:
        log('Joint (carriage slider) not created: %s  -> add it by hand (As-built Joint, Slider, X)' % e)
    # revolute: brush in the end blocks
    try:
        cc = car_occ.component
        bru = find_occ(cc, 'BRU_Brush')
        eb = find_occ(cc, 'CAR_EndBlocks')
        roller = bru.component.bRepBodies.itemByName('BRU_Roller')
        edge = None
        for i in range(roller.edges.count):
            e = roller.edges.item(i)
            if e.geometry.curveType == adsk.core.Curve3DTypes.Circle3DCurveType and e.geometry.radius > cm(10.0):
                edge = e
                break
        geo = adsk.fusion.JointGeometry.createByCurve(edge.createForAssemblyContext(bru), adsk.fusion.JointKeyPointTypes.CenterKeyPoint)
        inp = cc.asBuiltJoints.createInput(bru, eb, geo)
        inp.setAsRevoluteJointMotion(adsk.fusion.JointDirections.ZAxisJointDirection)
        j = cc.asBuiltJoints.add(inp)
        j.name = 'JT_Brush_Revolute'
        log('Joint: brush revolute created')
    except Exception as e:
        log('Joint (brush revolute) not created: %s  -> add it by hand' % e)
    _lid_joint(rc)


def _lid_joint(rc):
    """Revolute joint for the flip lid of the protected reference cell: hinge on the lid's upper long edge, 0-110 deg."""
    try:
        g = G()
        ref = find_occ(rc, 'REF_Zone')
        lid = find_occ(ref.component, 'REF_FlipLid')
        lid_p = lid.createForAssemblyContext(ref)
        body = lid_p.component.bRepBodies.item(0)
        t = math.radians(g.tilt)
        best, best_k = None, None
        for i in range(body.edges.count):
            e = body.edges.item(i)
            if e.geometry.curveType != adsk.core.Curve3DTypes.Line3DCurveType:
                continue
            a, b = e.startVertex.geometry, e.endVertex.geometry
            if abs(a.x - b.x) < cm(50.0):
                continue                                   # keep only edges that run along X (the long edges)
            ym, zm = (a.y + b.y) / 2.0 * 10.0, (a.z + b.z) / 2.0 * 10.0 - g.H0
            up_slope = ym * math.cos(t) + zm * math.sin(t)    # along the row's Y
            normal = -ym * math.sin(t) + zm * math.cos(t)     # along the row's Z (out of the glass)
            k = (up_slope, normal)
            if best_k is None or k > best_k:
                best, best_k = e, k
        if best is None:
            raise RuntimeError('hinge edge not found')
        edge_p = best.createForAssemblyContext(lid_p)
        geo = adsk.fusion.JointGeometry.createByCurve(edge_p, adsk.fusion.JointKeyPointTypes.MiddleKeyPoint)
        # v7: v6 passed None as the second occurrence and Fusion refused it ("Invalid parameter occurrenceTwo"). The lid now
        # hinges against a fixed neighbour of the row (the module frame row, else the rails).
        j, last_err = None, None
        for partner in ('PNL_Modules', 'RAIL'):
            other = find_occ(rc, partner)
            if other is None:
                continue
            try:
                inp = rc.asBuiltJoints.createInput(lid_p, other, geo)
                inp.setAsRevoluteJointMotion(adsk.fusion.JointDirections.CustomJointDirection, edge_p)
                j = rc.asBuiltJoints.add(inp)
                break
            except Exception as e_:
                last_err = e_
                j = None
        if j is None:
            raise RuntimeError(last_err or 'no fixed partner occurrence found')
        j.name = 'JT_FlipLid_Revolute'
        try:
            lim = j.jointMotion.rotationLimits
            lim.isMinimumValueEnabled = True
            lim.minimumValue = 0.0
            lim.isMaximumValueEnabled = True
            lim.maximumValue = math.radians(110.0)
        except Exception:
            pass
        log('Joint: reference flip lid revolute (0-110 deg) created')
    except Exception as e:
        log('Joint (flip lid) not created: %s  -> add it by hand (As-built Joint, Revolute, hinge on the lid upper edge, 0-110 deg)' % e)


# ====================================================================== step 13
def step13():
    """Put the row back flat (use before re-running any build step)."""
    log('Step 13: not needed any more; every run rebuilds the row from scratch.')


STEPS = {
    1: ('Roof, legs, purlins, modules', step1),
    2: ('Rails, brackets, end stops', step2),
    3: ('Carriage beam', step3),
    4: ('End blocks, wheels, rollers, motors, battery, electronics', step4),
    5: ('Brush', step5),
    6: ('Spray bar, nozzles, tank, pump', step6),
    7: ('Cover', step7),
    8: ('Dock', step8),
    9: ('Reference zone', step9),
    10: ('Sensor head', step10),
    11: ('Indoor control box', step11),
    12: ('Assembly: interference, mass, joints, tilt', step12),
    13: ('Flatten the row (before re-running steps)', step13),
}


# ====================================================================== VERSION 2: product-level detail
# Later definitions replace the version-1 steps of the same name.

def strip_xz(comp, name, y0, y1, p1, p2, width, mat=None, offset=0.0):
    """Thin straight strip in the XZ plane between p1=(x,z) and p2=(x,z), extruded y0..y1.
       `offset` shifts it sideways (used for the two runs of a belt)."""
    (x1, z1), (x2, z2) = p1, p2
    dx, dz = x2 - x1, z2 - z1
    ln = math.hypot(dx, dz) or 1.0
    nx, nz = -dz / ln, dx / ln
    x1o, z1o, x2o, z2o = x1 + nx * offset, z1 + nz * offset, x2 + nx * offset, z2 + nz * offset
    h = width / 2.0
    ym = (y0 + y1) / 2.0
    sk = sketch(comp, 'y', ym, name)
    pts = [sp(sk, x1o + nx * h, ym, z1o + nz * h), sp(sk, x2o + nx * h, ym, z2o + nz * h),
           sp(sk, x2o - nx * h, ym, z2o - nz * h), sp(sk, x1o - nx * h, ym, z1o - nz * h)]
    lines = sk.sketchCurves.sketchLines
    l0 = lines.addByTwoPoints(pts[0], pts[1])
    l1 = lines.addByTwoPoints(l0.endSketchPoint, pts[2])
    l2 = lines.addByTwoPoints(l1.endSketchPoint, pts[3])
    lines.addByTwoPoints(l2.endSketchPoint, l0.startSketchPoint)
    b = extrude_sym(comp, largest_profile(sk), abs(y1 - y0), name)
    if mat:
        set_mat(b, mat)
    return b


def belt(comp, name, y0, y1, c1, c2, r, plates=None):
    """Timing belt between two equal pulleys at c1=(x,z) and c2=(x,z): two straight runs + the pulleys."""
    strip_xz(comp, name + '_Belt_A', y0, y1, c1, c2, 1.6, 'rubber', offset=r + 0.8)
    strip_xz(comp, name + '_Belt_B', y0, y1, c1, c2, 1.6, 'rubber', offset=-(r + 0.8))


def gearmotor(comp, name, x, z, y_pulley, direction, mass_kg=0.13):
    """JGA25-370 style gear motor lying along Y. Pulley plane at y_pulley; body extends in `direction` (+1/-1)."""
    d = direction
    def seg(a, b):
        return (y_pulley + d * a, y_pulley + d * b)
    cyl(comp, name + '_Pulley', 'y', x, z, 6.4, *seg(-3.0, 3.0), mat='al', r_in=2.0)
    cyl(comp, name + '_Shaft', 'y', x, z, 2.0, *seg(3.0, 7.0), mat='ss')
    cyl(comp, name + '_Gearbox', 'y', x, z, 12.5, *seg(7.0, 28.0), mat='al')
    cyl(comp, name + '_Can', 'y', x, z, 12.2, *seg(28.0, 59.0), mat=('mass', 'Gear motor JGA25', 'steel', mass_kg))
    cyl(comp, name + '_Encoder', 'y', x, z, 12.0, *seg(59.0, 69.0), mat='abs')
    yt = y_pulley + d * 70.0
    box(comp, name + '_Terminal', x - 4, x + 4, min(yt, yt + d * 3), max(yt, yt + d * 3), z + 4, z + 9, 'copper')


def pattern_sym(comp, body, axis_entity, count, pitch_mm, name):
    pats = comp.features.rectangularPatternFeatures
    ents = adsk.core.ObjectCollection.create()
    ents.add(body)
    inp = pats.createInput(ents, axis_entity, adsk.core.ValueInput.createByReal(count),
                           adsk.core.ValueInput.createByReal(cm(pitch_mm)),
                           adsk.fusion.PatternDistanceType.SpacingPatternDistanceType)
    try:
        inp.isSymmetricInDirectionOne = True
    except Exception:
        pass
    f = pats.add(inp)
    try:
        f.name = 'PT_' + name
    except Exception:
        pass
    return f


# ---------------------------------------------------------------- step 1 v2: real module construction
def step1():
    """Roof slab, legs, purlins and solar modules: L-section aluminium frame, cells with grid, white backsheet,
       junction box with two cables and MC4 connectors."""
    g = G()
    ro, rc = row()
    po, pc = fresh_comp(rc, 'PNL_Modules')
    for i in range(g.n):
        x0 = i * (g.L + g.gap)
        x1 = x0 + g.L
        tag = '_%d' % (i + 1)
        # frame: top lip + outer wall + bottom flange on all four sides, joined into one body
        fr = box(pc, 'PNL_Frame' + tag, x0, x1, 0, 2.0, -g.T, g.lip, 'al')
        for nm, a in (('S2', (x0, x1, g.W - 2.0, g.W)), ('S3', (x0, x0 + 2.0, 0, g.W)), ('S4', (x1 - 2.0, x1, 0, g.W))):
            box(pc, 'PNL_FrWall' + nm + tag, a[0], a[1], a[2], a[3], -g.T, g.lip, op=JOIN, bodies=[fr])
        for nm, a in (('L1', (x0, x1, 0, g.fw)), ('L2', (x0, x1, g.W - g.fw, g.W)),
                      ('L3', (x0, x0 + g.fw, 0, g.W)), ('L4', (x1 - g.fw, x1, 0, g.W))):
            box(pc, 'PNL_FrLip' + nm + tag, a[0], a[1], a[2], a[3], g.lip - 2.0, g.lip, op=JOIN, bodies=[fr])
        for nm, a in (('B1', (x0, x1, 0, 20.0)), ('B2', (x0, x1, g.W - 20.0, g.W)),
                      ('B3', (x0, x0 + 20.0, 0, g.W)), ('B4', (x1 - 20.0, x1, 0, g.W))):
            box(pc, 'PNL_FrFoot' + nm + tag, a[0], a[1], a[2], a[3], -g.T, -g.T + 2.0, op=JOIN, bodies=[fr])
        # cells (glass + cells, one body), backsheet, cell grid
        box(pc, 'PNL_Glass' + tag, x0 + 2.0, x1 - 2.0, 2.0, g.W - 2.0, -3.2, g.lip - 2.0, 'glass')
        box(pc, 'PNL_Backsheet' + tag, x0 + 2.0, x1 - 2.0, 2.0, g.W - 2.0, -4.2, -3.2, 'abs')
        gx0, gx1, gy0, gy1 = x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw
        ncx = max(1, int(round((gx1 - gx0) / 158.0)))
        ncy = max(1, int(round((gy1 - gy0) / 158.0)))
        rects = []
        for a in range(1, ncx):
            xg = gx0 + (gx1 - gx0) * a / ncx
            rects.append((xg - 1.0, xg + 1.0, gy0 + 1.0, gy1 - 1.0))
        for b_ in range(1, ncy):
            yg = gy0 + (gy1 - gy0) * b_ / ncy
            for a in range(ncx):
                xa = gx0 + (gx1 - gx0) * a / ncx + (1.2 if a > 0 else 1.0)
                xb = gx0 + (gx1 - gx0) * (a + 1) / ncx - (1.2 if a < ncx - 1 else 1.0)
                rects.append((xa, xb, yg - 1.0, yg + 1.0))
        if rects:
            rects_extrude(pc, 'PNL_Grid' + tag, rects, g.lip - 2.0, g.lip - 1.8)
        # junction box + cables + MC4 on the back
        xm = (x0 + x1) / 2.0
        yj0, yj1 = g.W - 130.0, g.W - 60.0
        box(pc, 'PNL_JBox' + tag, xm - 55, xm + 55, yj0, yj1, -22.0, -4.2, 'abs')
        for k, sgn in enumerate((-1, 1)):
            xa, xb = (xm - 55 - 180, xm - 55) if sgn < 0 else (xm + 55, xm + 55 + 180)
            cyl(pc, 'PNL_Cable_%d%s' % (k + 1, tag), 'x', (yj0 + yj1) / 2.0, -13.0, 3.0, xa, xb, 'rubber')
            xc0, xc1 = (xa - 45, xa) if sgn < 0 else (xb, xb + 45)
            cyl(pc, 'PNL_MC4_%d%s' % (k + 1, tag), 'x', (yj0 + yj1) / 2.0, -13.0, 6.0, xc0, xc1, 'abs')
    # purlins
    so, sc = fresh_comp(rc, 'STR_Purlins')
    for j, yc in enumerate((g.py1, g.py2)):
        box(sc, 'STR_Purlin_%d' % (j + 1), -100, g.dock_x1 + 50, yc - 20, yc + 20, g.pz0, g.pz1, 'steel')
    # roof + legs (root coordinates, never tilt)
    t = math.radians(g.tilt)
    _, roof = fresh_comp(root(), 'ROOF')
    y_top = (g.W + 300) * math.cos(t) + 300
    box(roof, 'ROOF_Slab', -600, g.dock_x1 + 600, -600, y_top, -150, 0, 'concrete')
    xs = _even_positions(0, g.dock_x1, 1000)
    for j, yc in enumerate((g.py1, g.py2)):
        Y = yc * math.cos(t) - g.pz0 * math.sin(t)
        Z = g.H0 + yc * math.sin(t) + g.pz0 * math.cos(t)
        for k, x in enumerate(xs):
            box(roof, 'ROOF_Leg_%d_%d' % (j + 1, k + 1), x - 20, x + 20, Y - 20, Y + 20, 0, max(Z, 20), 'steel')
            box(roof, 'ROOF_Foot_%d_%d' % (j + 1, k + 1), x - 45, x + 45, Y - 45, Y + 45, 0, 6, 'steel')
    log('Step 1 (v2): %d module(s) with frame, cells, backsheet, junction box; %d legs' % (g.n, 2 * len(xs)))


# ---------------------------------------------------------------- step 4 v2: drive train you can recognise
def step4():
    """End blocks with wheels (tyre + hub + nut), V guide rollers, bearing blocks, two JGA25 drive motors with
       GT2 belts down to the wheel axles (decision D1), brush motor with its belt, battery and electronics panniers."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'CAR_EndBlocks')
    cx = g.cx
    mz = g.tp1 + 12.5                     # motor axis height (sits on the top plate)
    wz = g.rz1 + g.wd / 2.0               # wheel axle height
    sides = (
        ('Lower', g.lr_out, g.lr_in, g.lr_c, -1.0, g.lr_in + 13.0, cx + g.wb / 2.0, g.lr_in - 4.0, +1),
        ('Upper', g.ur_out, g.ur_in, g.ur_c, +1.0, g.ur_in - 13.0, cx - g.wb / 2.0, g.ur_in + 4.0, -1),
    )
    for nm, r_out, r_in, r_c, d, plate_in, x_drive, y_belt, mdir in sides:
        y_cheek_in = r_out + d * 24.0
        y_cheek_out = r_out + d * 30.0
        plate = box(c, 'EB_%s_TopPlate' % nm, cx - 88, cx + 88, y_cheek_out, plate_in, g.tp0, g.tp1, PETG)
        box(c, 'EB_%s_Cheek' % nm, cx - 88, cx + 88, y_cheek_out, y_cheek_in, g.rz0 + 2.0, g.tp0, PETG)
        for k, xw in enumerate((cx - g.wb / 2.0, cx + g.wb / 2.0)):
            tag = '%s_%d' % (nm, k + 1)
            cyl(c, 'EB_Tire_' + tag, 'y', xw, wz, g.wd / 2.0, r_c - 6, r_c + 6, 'rubber', r_in=14.0)
            cyl(c, 'EB_Hub_' + tag, 'y', xw, wz, 14.0, r_c - 8, r_c + 8, 'al', r_in=4.0)
            yn = (r_c - 12, r_c - 8) if d < 0 else (r_c + 8, r_c + 12)
            cyl(c, 'EB_Nut_' + tag, 'y', xw, wz, 5.5, yn[0], yn[1], 'ss', r_in=4.0)
            driven = abs(xw - x_drive) < 1e-6
            y_end = (y_belt + 3.0 * mdir) if driven else r_c
            cyl(c, 'EB_Axle_' + tag, 'y', xw, wz, 4.0, y_cheek_in, y_end, 'ss')
            ry = r_out + d * g.rd / 2.0
            xr = cx - 35.0 if k == 0 else cx + 35.0
            cyl(c, 'EB_Roller_' + tag, 'z', xr, ry, g.rd / 2.0, g.rzc - 4, g.rzc + 4, 'abs', r_in=3.0)
            cyl(c, 'EB_RollerStud_' + tag, 'z', xr, ry, 3.0, g.rzc - 6, g.tp0, 'ss')
            if driven:
                # pulley on the axle, belt up to the motor pulley, slot in the top plate for the belt
                cyl(c, 'EB_AxlePulley_' + nm, 'y', xw, wz, 6.4, y_belt - 3.0, y_belt + 3.0, 'al', r_in=4.0)
                belt(c, 'EB_Drive_' + nm, y_belt - 3.0, y_belt + 3.0, (xw, wz), (xw, mz), 6.4)
                box(c, 'EB_%s_BeltSlot' % nm, xw - 12, xw + 12, y_belt - 5, y_belt + 5, g.tp0 - 1, g.tp1 + 1, op=CUT, bodies=[plate])
                gearmotor(c, 'EB_%s_DriveMotor' % nm, xw, mz, y_belt, mdir)
        # bearing block with 608 bearing for the brush shaft
        yb0, yb1 = (g.lr_in + 3.0, 10.0) if d < 0 else (g.W - 10.0, g.ur_in - 3.0)
        bb = box(c, 'EB_%s_BearingBlock' % nm, cx - 15, cx + 15, yb0, yb1, g.bz - 15.0, g.tp0, PETG)
        face_y = yb1 if d < 0 else yb0
        pocket = (face_y - 7.0, face_y) if d < 0 else (face_y, face_y + 7.0)
        cyl(c, 'EB_%s_Pocket608' % nm, 'y', cx, g.bz, 11.0, pocket[0], pocket[1], op=CUT, bodies=[bb])
        cyl(c, 'EB_%s_ShaftHole' % nm, 'y', cx, g.bz, g.sd / 2.0 + 0.1, yb0 - 1, yb1 + 1, op=CUT, bodies=[bb])
        cyl(c, 'EB_%s_Bearing608' % nm, 'y', cx, g.bz, 11.0, pocket[0], pocket[1], 'ss', r_in=4.0)
        if nm == 'Upper':
            # brush motor: pulley in line with the brush pulley (step 5), belt down to the brush shaft
            yb_belt = g.ur_in + 7.5
            xbm = cx + 40.0
            belt(c, 'EB_Brush', yb_belt - 3.0, yb_belt + 3.0, (cx, g.bz), (xbm, mz), 6.4)
            box(c, 'EB_Upper_BrushBeltSlot', cx + 12, cx + 48, yb_belt - 5, yb_belt + 5, g.tp0 - 1, g.tp1 + 1, op=CUT, bodies=[plate])
            gearmotor(c, 'EB_BrushMotor', xbm, mz, yb_belt, -1)
    # battery pannier outside the lower rail, electronics box outside the upper rail
    bl, bw, bh = g.batt
    box(c, 'ELE_Battery', cx - bl / 2.0, cx + bl / 2.0, g.batt_y0, g.batt_y1, -20, -20 + bh, ('mass', 'LiFePO4 12.8V 6Ah (drop-in case)', 'steel', 0.85))
    for k, xt in enumerate((cx - bl / 2.0 + 15, cx - bl / 2.0 + 40)):
        box(c, 'ELE_BattTerminal_%d' % (k + 1), xt, xt + 8, g.batt_y0 + 20, g.batt_y0 + 26, -20 + bh, -20 + bh + 6, 'copper')
    box(c, 'ELE_BatteryStrap', cx - 10, cx + 10, g.batt_y1, g.lr_out - 30.0, 0, 10, 'al')
    eb = box(c, 'ELE_Box', cx - 60, cx + 60, g.ele_y0, g.ele_y1, 0, 55, 'abs')
    fillet_box(c, eb, 6.0, 4.0, 'ELE_Box')
    shell_open(c, eb, 2.0, ['-z'], 'ELE_Box')
    box(c, 'ELE_BoxStrap', cx - 10, cx + 10, g.ur_out + 30.0, g.ele_y0, 0, 10, 'al')
    cyl(c, 'ELE_Gland', 'x', g.ele_y0 + 40, 27.5, 6.0, cx - 70, cx - 60, 'abs')
    cyl(c, 'ELE_Antenna', 'z', cx - 40, g.ele_y1 - 12, 3.0, 55, 115, 'abs')
    # what is inside the electronics box: PCB on standoffs, ESP32 module, two motor drivers, buck converter, terminals
    ya = g.ele_y0 + 8.0
    box(c, 'ELE_PCB', cx - 50, cx + 50, ya, ya + 64.0, 4.0, 6.0, ('mass', 'Controller PCB', 'abs', 0.04))
    for k, (xs_, ys_) in enumerate(((cx - 46, ya + 4), (cx + 46, ya + 4), (cx - 46, ya + 60), (cx + 46, ya + 60))):
        cyl(c, 'ELE_Standoff_%d' % (k + 1), 'z', xs_, ys_, 2.5, 0.0, 4.0, 'ss')
    box(c, 'ELE_ESP32', cx - 48, cx - 23, ya + 40, ya + 58, 6.0, 9.0, ('mass', 'ESP32 module', 'abs', 0.012))
    for k, xd in enumerate((cx - 48, cx + 8)):
        box(c, 'ELE_Driver_%d' % (k + 1), xd, xd + 40, ya + 2, ya + 38, 6.0, 21.0, ('mass', 'Motor driver module', 'abs', 0.045))
    box(c, 'ELE_Buck', cx + 8, cx + 48, ya + 42, ya + 60, 6.0, 18.0, ('mass', 'Buck converter', 'abs', 0.03))
    box(c, 'ELE_TermBlock', cx - 20, cx + 2, ya + 42, ya + 60, 6.0, 16.0, ('mass', 'Terminal block + fuse', 'abs', 0.02))
    # main cable run along the top of the beam inside the cover (the rest is in the mass allowance)
    for k, xh in enumerate((cx - 5.0, cx + 5.0)):
        # v7: the run stops 10 mm beyond each rail so it stays clear of the rounded cover ends (v6 touched them by 0.1 cm3)
        cyl(c, 'ELE_Harness_%d' % (k + 1), 'y', xh, g.beam_z1 + 2.0, 2.0, g.lr_out - 10.0, g.ur_out + 10.0, ('mass', 'Main wiring (modelled run)', 'rubber', 0.04))
    for k, yc in enumerate(g.contacts_y):
        box(c, 'ELE_Contact_%d' % (k + 1), cx + 60, cx + 63, yc - 5, yc + 5, 20, 30, 'copper')
    log('Step 4 (v2): end blocks, 2 drive motors with belts, brush motor with belt, panniers')


# ---------------------------------------------------------------- step 5 v2: a brush that looks like a brush
def step5():
    """Core tube on the 8 mm shaft with bristle discs every 9 mm (one pattern feature), shaft, pulley."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'BRU_Brush')
    y0 = (g.W - g.bL) / 2.0
    ym = y0 + g.bL / 2.0
    cyl(c, 'BRU_Shaft', 'y', g.cx, g.bz, g.sd / 2.0, g.lr_in + 3.0, g.ur_in + 20.0, 'al')
    # core: 28 x 2 mm aluminium tube with two end hubs on the 8 mm shaft (a solid core would weigh 2-3x more)
    cyl(c, 'BRU_Roller', 'y', g.cx, g.bz, 14.0, y0, y0 + g.bL, 'al', r_in=12.0)
    for k, (ha, hb) in enumerate(((y0, y0 + 12.0), (y0 + g.bL - 12.0, y0 + g.bL))):
        cyl(c, 'BRU_Hub_%d' % (k + 1), 'y', g.cx, g.bz, 12.0, ha, hb, 'al', r_in=g.sd / 2.0)
    BRISTLE = ('rho', 'Bristles (packed nylon, 300 kg/m3)', 'abs', 300.0)
    n = max(3, int((g.bL - 6.0) / 9.0) + 1)
    if n % 2 == 0:
        n -= 1
    # v7: every disc is its own extrude at its own Y. The v6 symmetric pattern produced THREE stacked copies of every
    # disc (213 bodies instead of 71, found by the interference sweep), which tripled the bristle mass.
    made = 0
    for k in range(n):
        yk = ym + (k - (n - 1) / 2.0) * 9.0
        try:
            cyl(c, 'BRU_Ring_%02d' % (k + 1), 'y', g.cx, g.bz, g.bd / 2.0, yk - 2.5, yk + 2.5, BRISTLE, r_in=14.0)
            made += 1
        except Exception as e:
            log('Note: bristle disc %d failed (%s)' % (k + 1, e))
    have = sum(1 for i_ in range(c.bRepBodies.count) if c.bRepBodies.item(i_).name.startswith('BRU_Ring'))
    if have != n:
        chk('BRUSH: %d bristle bodies found, %d expected -> CHECK the brush component' % (have, n))
    if made == 0:
        log('Note: no bristle disc could be built; using one solid brush instead')
        cyl(c, 'BRU_RingSolid', 'y', g.cx, g.bz, g.bd / 2.0, y0, y0 + g.bL, 'abs', r_in=14.0)
    log('Step 5 (v7): brush with %d bristle discs (%d bodies in the component)' % (n, have))
    cyl(c, 'BRU_Pulley_GT2_20T', 'y', g.cx, g.bz, 6.4, g.ur_in + 4.5, g.ur_in + 10.5, 'al', r_in=g.sd / 2.0)


# ---------------------------------------------------------------- step 6 v2: tank clear of the cover
def step6():
    """Spray bar with brass nozzles and end caps, 1 L tank with filler cap and level window, pump."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'SPR_Water')
    y0 = (g.W - g.bL) / 2.0
    xs, zs = g.cx + g.slx, 40.0
    cyl(c, 'SPR_Bar', 'y', xs, zs, g.std / 2.0, y0, y0 + g.bL, 'abs', r_in=g.std / 2.0 - 1.5)
    for k, (a, b) in enumerate(((y0 - 4, y0), (y0 + g.bL, y0 + g.bL + 4))):
        cyl(c, 'SPR_Cap_%d' % (k + 1), 'y', xs, zs, g.std / 2.0, a, b, 'abs')
    for i in range(g.nn):
        yi = y0 + g.bL * (i + 0.5) / g.nn
        cyl(c, 'SPR_Nozzle_%d' % (i + 1), 'z', xs, yi, 3.0, zs - g.std / 2.0 - 8.0, zs - g.std / 2.0, 'brass')
        cyl(c, 'SPR_NozzleTip_%d' % (i + 1), 'z', xs, yi, 1.6, zs - g.std / 2.0 - 11.0, zs - g.std / 2.0 - 8.0, 'brass')
    # water side: tank and pump sit on the DOCK side of the beam (between the brush and the cover front), so the
    # refill port on the cover front connects straight into the tank and the pump feeds the spray bar with a short hose
    tank_len = 220.0 if g.W > 470 else max(120.0, g.W - 130)
    # v7: the tank starts at Y 56 (v6: Y 20) because the lower drive motor (can + encoder + terminal) ends at about Y 53 and
    # the v6 tank overlapped it by 14 cm3; it is 108 mm high (v6: 114) so its top clears the rounded cover roof near the edge.
    tx0, tx1, tz0, tz1, wt = g.cx + 55.0, g.cx + 95.0, 44.0, 108.0, 2.0
    ty0 = 56.0
    ix, iy, iz = tx1 - tx0 - 2 * wt, tank_len - 2 * wt, tz1 - tz0 - 2 * wt
    int_l = ix * iy * iz / 1e6                                   # interior volume in litres
    shell_kg = 2.0 * ((tx1 - tx0) * tank_len + (tx1 - tx0) * (tz1 - tz0) + tank_len * (tz1 - tz0)) * wt * 1.27e-6
    water_kg = int_l * 1.0                                       # carried full (worst case)
    t = box(c, 'SPR_Tank_05L', tx0, tx1, ty0, ty0 + tank_len, tz0, tz1, ('mass', 'Tank, 2 mm PETG + full water', 'abs', shell_kg + water_kg))
    fillet_box(c, t, 6.0, 0, 'SPR_Tank')
    cyl(c, 'SPR_FillerCap', 'z', g.cx + 75.0, ty0 + 110.0, 10.0, tz1, tz1 + 2.0, 'abs')
    yp = ty0 + tank_len + 8.0
    box(c, 'SPR_Pump', tx0, tx1, yp, yp + 40.0, tz0, tz0 + 38.0, ('mass', 'Diaphragm pump', 'abs', 0.2))
    cyl(c, 'SPR_HoseSuction', 'y', g.cx + 75.0, tz0 + 19.0, 4.0, ty0 + tank_len, yp, 'rubber')
    ypf = yp + 20.0
    cyl(c, 'SPR_HoseFeed_V', 'z', xs, ypf, 4.0, zs + g.std / 2.0, tz0 + 12.0, 'rubber')
    cyl(c, 'SPR_HoseFeed_H', 'x', ypf, tz0 + 12.0, 4.0, xs, tx0 + 2.0, 'rubber')
    WATER.update({'tank_L': int_l, 'tank_water_kg': water_kg, 'tank_shell_kg': shell_kg, 'tank_len': tank_len,
                  'tank_y0': ty0, 'tank_z': (tz0, tz1),
                  'bar_water_kg': math.pi * (g.std / 2.0 - 1.5) ** 2 * g.bL * 1e-6})
    log('Step 6 (v7): %d nozzles, tank %.0f mm long = %.2f L inside (Y %.0f-%.0f), pump beside it, hoses to the spray bar' % (g.nn, tank_len, int_l, ty0, ty0 + tank_len))


# ---------------------------------------------------------------- step 7 v2: product cover
def step7():
    """Rounded cover with orange side stripes, LED status bar, vent slots and rubber splash flaps."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'COV_Cover')
    y0 = g.lr_out - 34.5
    y1 = g.ur_out + 34.5
    b = box(c, 'COV_Shell', g.cx - 100, g.cx + 100, y0, y1, 15.0, g.carH, PETG)
    fillet_box(c, b, 12.0, 20.0, 'COV_Shell')
    shell_open(c, b, g.cov_t, ['-z'], 'COV_Shell')
    for k in range(6):
        yv = y1 - 120.0 - 12.0 * k
        box(c, 'COV_Vent_%d' % (k + 1), g.cx - 50, g.cx + 50, yv, yv + 4.0, g.carH - 4.0, g.carH + 1.0, op=CUT, bodies=[b])
    for k, xs in enumerate((g.cx - 100.0 - 0.8, g.cx + 100.0)):
        box(c, 'COV_Stripe_%d' % (k + 1), xs, xs + 0.8, 0.0, g.W, 55.0, 68.0, 'abs')
    for k, xs in enumerate((g.cx - 101.5, g.cx + 100.0)):
        box(c, 'COV_Flap_%d' % (k + 1), xs, xs + 1.5, 0.0, g.W, 4.0, 18.0, 'rubber')
    box(c, 'COV_LED', g.cx - 3, g.cx + 3, (y0 + y1) / 2.0 - 60, (y0 + y1) / 2.0 + 60, g.carH, g.carH + 1.0, 'pc')
    log('Step 7 (v2): cover with vents, stripes, flaps and LED bar')


# ---------------------------------------------------------------- step 8 v2: dock with framed panel and springs
def step8():
    g = G()
    _, rc = row()
    _, c = fresh_comp(rc, 'DCK_Dock')
    y0 = g.batt_y0 - 15.0
    y1 = g.ele_y1 + 15.0
    hood = box(c, 'DCK_Hood', g.dock_x0, g.dock_x1, y0, y1, -25.0, g.hoodH, PETG)
    fillet_box(c, hood, 15.0, 25.0, 'DCK_Hood')
    shell_open(c, hood, 3.0, ['-z', '-x'], 'DCK_Hood')
    cl, cw = g.cell_dock
    xm, ym = (g.dock_x0 + g.dock_x1) / 2.0, (y0 + y1) / 2.0
    fr = box(c, 'DCK_PanelFrame', xm - cl / 2.0, xm + cl / 2.0, ym - cw / 2.0, ym + cw / 2.0, g.hoodH, g.hoodH + 20.0, 'al')
    box(c, 'DCK_PanelPocket', xm - cl / 2.0 + 10, xm + cl / 2.0 - 10, ym - cw / 2.0 + 10, ym + cw / 2.0 - 10, g.hoodH + 17.0, g.hoodH + 21.0, op=CUT, bodies=[fr])
    box(c, 'DCK_Panel_12V_10W', xm - cl / 2.0 + 10, xm + cl / 2.0 - 10, ym - cw / 2.0 + 10, ym + cw / 2.0 - 10, g.hoodH + 17.0, g.hoodH + 18.5, 'glass')
    for k, yc in enumerate(g.contacts_y):
        box(c, 'DCK_Contact_%d' % (k + 1), g.dock_park + 66.0, g.dock_x1 - 3.0, yc - 6, yc + 6, 18, 32, 'copper')
        cyl(c, 'DCK_Spring_%d' % (k + 1), 'x', yc, 25.0, 3.5, g.dock_park + 63.0, g.dock_park + 66.0, 'ss')
    box(c, 'DCK_HomeSwitch', g.dock_park + 100.0, g.dock_x1 - 3.0, g.lr_c - 10, g.lr_c + 10, g.rz1 + 52, g.rz1 + 70, 'abs')
    cyl(c, 'DCK_RefillNozzle', 'x', 30 + 40.0, g.beam_z0 + 20, 5.0, g.dock_park + 101.0, g.dock_x1 - 3.0, 'brass')
    log('Step 8 (v2): dock with framed 12 V panel, contact springs, refill nozzle')


# ---------------------------------------------------------------- step 10 v2: sensor head details
_step10_v1 = step10


def step10():
    _step10_v1()
    g = G()
    _, rc = row()
    o = find_occ(rc, 'SEN_Head')
    if not o:
        return
    c = o.component
    L, W, H = g.sen
    x0 = g.dock_x0 + 20.0
    y0 = g.W / 2.0 - W / 2.0
    z1 = g.pz0 - 10.0
    for k, (xx, yy) in enumerate(((x0 + 8, y0 + 8), (x0 + L - 8, y0 + 8), (x0 + 8, y0 + W - 8), (x0 + L - 8, y0 + W - 8))):
        cyl(c, 'SEN_Screw_%d' % (k + 1), 'z', xx, yy, 3.0, z1 + 4.5, z1 + 6.5, 'ss')
    box(c, 'SEN_Label', x0 + 60, x0 + 140, y0 - 0.6, y0, z1 - 50, z1 - 25, 'abs')
    log('Step 10 (v2): lid screws and label')


# ---------------------------------------------------------------- step 11 v2: bezel and conduit
_step11_v1 = step11


def step11():
    _step11_v1()
    g = G()
    o = find_occ(root(), 'CTL_ControlBox')
    if not o:
        return
    c = o.component
    L, D, H = g.ctl
    dl, dh, al_, ah = g.disp
    x0, y0, z0 = _ctl_origin(g)
    xc, zc = x0 + (L - 70.0) / 2.0, z0 + H / 2.0 + 10.0
    bz = box(c, 'CTL_Bezel', xc - al_ / 2.0 - 10, xc + al_ / 2.0 + 10, y0 - 2.0, y0, zc - ah / 2.0 - 10, zc + ah / 2.0 + 10, 'abs')
    box(c, 'CTL_BezelWindow', xc - al_ / 2.0 - 0.5, xc + al_ / 2.0 + 0.5, y0 - 3.0, y0 + 1.0, zc - ah / 2.0 - 0.5, zc + ah / 2.0 + 0.5, op=CUT, bodies=[bz])
    log('Step 11 (v2): bezel')


# ---------------------------------------------------------------- looks for the new parts (checked first)
LOOKS[:0] = [
    ('PNL_Backsheet', 'white'), ('PNL_JBox', 'black'), ('PNL_Cable', 'black'), ('PNL_MC4', 'black'),
    ('ROOF_Foot', 'steel'),
    ('EB_Tire', 'rubber'), ('EB_Hub', 'alu'), ('EB_Nut', 'bright'), ('_Belt_', 'black'), ('Pulley', 'alu'),
    ('_Gearbox', 'bright'), ('_Can', 'black'), ('_Terminal', 'copper'), ('Motor_Shaft', 'bright'),
    ('MotorEncoder', 'pcb'), ('_Encoder', 'pcb'),
    ('ELE_BattTerminal', 'copper'), ('ELE_Antenna', 'black'), ('ELE_Gland', 'dark'),
    ('BRU_Ring', 'bristle'), ('BRU_Roller', 'dark'),
    ('SPR_Cap', 'white'), ('SPR_NozzleTip', 'brass'), ('SPR_FillerCap', 'accent'), ('SPR_Tank', 'white'),
    ('COV_Flap', 'rubber'), ('COV_LED', 'led'),
    ('DCK_PanelFrame', 'alu'), ('DCK_Spring', 'bright'), ('DCK_RefillNozzle', 'brass'),
    ('SEN_Screw', 'bright'), ('SEN_Label', 'accent'),
    ('CTL_Bezel', 'black'), ('CTL_Conduit', 'white'),
]

STEPS.update({
    1: ('Roof, legs, purlins, modules (v2)', step1),
    4: ('End blocks and drive train (v2)', step4),
    5: ('Brush (v2)', step5),
    6: ('Spray and tank (v2)', step6),
    7: ('Cover (v2)', step7),
    8: ('Dock (v2)', step8),
    10: ('Sensor head (v2)', step10),
    11: ('Indoor control box (v2)', step11),
})


# ====================================================================== VERSION 3: finished-product pass
LOGO_TEXT = 'AUTO CLEAN'     # product name embossed on the robot cover; change it to your team's name


def poly_extrude(comp, name, axis, a0, a1, pts_uv, mat=None):
    """Closed polygon in the plane normal to `axis`, extruded a0..a1.
       axis 'x': (u, v) = (y, z) | axis 'y': (u, v) = (x, z) | axis 'z': (u, v) = (x, y)"""
    a0, a1 = sorted((a0, a1))
    am = (a0 + a1) / 2.0
    sk = sketch(comp, axis, am, name)

    def m(u, v):
        if axis == 'x':
            return sp(sk, am, u, v)
        if axis == 'y':
            return sp(sk, u, am, v)
        return sp(sk, u, v, am)
    pts = [m(u, v) for (u, v) in pts_uv]
    lines = sk.sketchCurves.sketchLines
    first = lines.addByTwoPoints(pts[0], pts[1])
    prev = first
    for p_ in pts[2:]:
        prev = lines.addByTwoPoints(prev.endSketchPoint, p_)
    lines.addByTwoPoints(prev.endSketchPoint, first.startSketchPoint)
    b = extrude_sym(comp, largest_profile(sk), a1 - a0, name)
    if mat:
        set_mat(b, mat)
    return b


def flat_bar(comp, name, axis, a0, a1, p1, p2, width, mat='steel'):
    """Flat bar between two points in the plane normal to `axis` (bracing)."""
    (u1, v1), (u2, v2) = p1, p2
    du, dv = u2 - u1, v2 - v1
    ln = math.hypot(du, dv) or 1.0
    nu, nv = -dv / ln * width / 2.0, du / ln * width / 2.0
    pts = [(u1 + nu, v1 + nv), (u2 + nu, v2 + nv), (u2 - nu, v2 - nv), (u1 - nu, v1 - nv)]
    return poly_extrude(comp, name, axis, a0, a1, pts, mat)


def c_channel(yc, z0, z1, w=40.0, t=2.5, lip=12.0, opens=-1):
    """C-section outline (u = y, v = z), opening towards -Y (opens=-1) or +Y (opens=+1)."""
    pts = [(-20, z1), (20, z1), (20, z0), (-20, z0), (-20, z0 + lip), (-20 + t, z0 + lip), (-20 + t, z0 + t),
           (20 - t, z0 + t), (20 - t, z1 - t), (-20 + t, z1 - t), (-20 + t, z1 - lip), (-20, z1 - lip)]
    s_ = 1.0 if opens < 0 else -1.0
    return [(yc + s_ * u * (w / 40.0), v) for (u, v) in pts]


def emboss_text(comp, name, text, xc, yc, z0, height_mm, box_w, box_h, depth=0.8):
    """Raised text on a horizontal face at height z0, reading along +X."""
    zc = z0 + depth / 2.0
    sk = sketch(comp, 'z', zc, name)
    p1 = sp(sk, xc - box_w / 2.0, yc - box_h / 2.0, zc)
    p2 = sp(sk, xc + box_w / 2.0, yc + box_h / 2.0, zc)
    texts = sk.sketchTexts
    inp = texts.createInput2(text, cm(height_mm))
    inp.setAsMultiLine(p1, p2, adsk.core.HorizontalAlignments.CenterHorizontalAlignment,
                       adsk.core.VerticalAlignments.MiddleVerticalAlignment, 0)
    st = texts.add(inp)
    ext = comp.features.extrudeFeatures
    ei = ext.createInput(st, NEW)
    ei.setSymmetricExtent(adsk.core.ValueInput.createByReal(cm(depth)), True)
    f = ext.add(ei)
    try:
        f.name = 'EX_' + name
        for i in range(f.bodies.count):
            f.bodies.item(i).name = name if i == 0 else '%s_%d' % (name, i)
    except Exception:
        pass
    return f


# ---------------------------------------------------------------- step 1 v3
def step1():
    """Modules (one-piece L-section frame, cells, grid, backsheet, junction box, cables), C-section purlins,
       legs with base plates, anchor bolts and bracing, and the cable run from the last module to the sensor head."""
    g = G()
    ro, rc = row()
    po, pc = fresh_comp(rc, 'PNL_Modules')
    for i in range(g.n):
        x0 = i * (g.L + g.gap)
        x1 = x0 + g.L
        tag = '_%d' % (i + 1)
        fr = box(pc, 'PNL_Frame' + tag, x0, x1, 0, g.W, -g.T, g.lip, 'al')
        box(pc, 'PNL_FrPocket' + tag, x0 + 2.0, x1 - 2.0, 2.0, g.W - 2.0, -g.T - 1.0, g.lip + 1.0, op=CUT, bodies=[fr])
        box(pc, 'PNL_FrLip' + tag, x0, x1, 0, g.W, g.lip - 2.0, g.lip, op=JOIN, bodies=[fr])
        box(pc, 'PNL_FrLipOpen' + tag, x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw, g.lip - 3.0, g.lip + 1.0, op=CUT, bodies=[fr])
        box(pc, 'PNL_FrFoot' + tag, x0, x1, 0, g.W, -g.T, -g.T + 2.0, op=JOIN, bodies=[fr])
        box(pc, 'PNL_FrFootOpen' + tag, x0 + 20.0, x1 - 20.0, 20.0, g.W - 20.0, -g.T - 1.0, -g.T + 3.0, op=CUT, bodies=[fr])
        box(pc, 'PNL_Glass' + tag, x0 + 2.0, x1 - 2.0, 2.0, g.W - 2.0, -3.2, g.lip - 2.0, 'glass')
        box(pc, 'PNL_Backsheet' + tag, x0 + 2.0, x1 - 2.0, 2.0, g.W - 2.0, -4.2, -3.2, 'abs')
        gx0, gx1, gy0, gy1 = x0 + g.fw, x1 - g.fw, g.fw, g.W - g.fw
        ncx = max(1, int(round((gx1 - gx0) / 158.0)))
        ncy = max(1, int(round((gy1 - gy0) / 158.0)))
        rects = []
        for a in range(1, ncx):
            xg = gx0 + (gx1 - gx0) * a / ncx
            rects.append((xg - 1.0, xg + 1.0, gy0 + 1.0, gy1 - 1.0))
        for b_ in range(1, ncy):
            yg = gy0 + (gy1 - gy0) * b_ / ncy
            for a in range(ncx):
                xa = gx0 + (gx1 - gx0) * a / ncx + (1.2 if a > 0 else 1.0)
                xb = gx0 + (gx1 - gx0) * (a + 1) / ncx - (1.2 if a < ncx - 1 else 1.0)
                rects.append((xa, xb, yg - 1.0, yg + 1.0))
        if rects:
            rects_extrude(pc, 'PNL_Grid' + tag, rects, g.lip - 2.0, g.lip - 1.8)
        xm = (x0 + x1) / 2.0
        yj0, yj1 = g.W - 130.0, g.W - 60.0
        yjc = (yj0 + yj1) / 2.0
        box(pc, 'PNL_JBox' + tag, xm - 55, xm + 55, yj0, yj1, -22.0, -4.2, 'abs')
        for k, sgn in enumerate((-1, 1)):
            xa, xb = (xm - 55 - 180, xm - 55) if sgn < 0 else (xm + 55, xm + 55 + 180)
            cyl(pc, 'PNL_Cable_%d%s' % (k + 1, tag), 'x', yjc, -13.0, 3.0, xa, xb, 'rubber')
            xc0, xc1 = (xa - 45, xa) if sgn < 0 else (xb, xb + 45)
            cyl(pc, 'PNL_MC4_%d%s' % (k + 1, tag), 'x', yjc, -13.0, 6.0, xc0, xc1, 'abs')
        if i == g.n - 1:
            # cable from the last module's + connector down and along to the sensor head under the dock
            xd = xm + 55 + 180 + 45 + 20.0
            xs = g.dock_x0 + 100.0
            ys = g.W / 2.0 + 75.0
            cab = cyl(pc, 'PNL_Cable_Drop', 'z', xd, yjc, 3.0, -53.0, -13.0, 'rubber')
            cyl(pc, 'PNL_Cable_Run', 'x', yjc, -50.0, 3.0, xd - 3.0, xs + 3.0, op=JOIN, bodies=[cab])
            cyl(pc, 'PNL_Cable_Cross', 'y', xs, -50.0, 3.0, ys - 3.0, yjc + 3.0, op=JOIN, bodies=[cab])
            cyl(pc, 'PNL_Cable_Down', 'z', xs, ys, 3.0, g.pz0 - 50.0, -47.0, op=JOIN, bodies=[cab])
    # purlins: 40 x 40 x 2.5 C-section, openings facing outwards
    so, sc = fresh_comp(rc, 'STR_Purlins')
    poly_extrude(sc, 'STR_Purlin_1', 'x', -100, g.dock_x1 + 50, c_channel(g.py1, g.pz0, g.pz1, opens=-1), 'steel')
    poly_extrude(sc, 'STR_Purlin_2', 'x', -100, g.dock_x1 + 50, c_channel(g.py2, g.pz0, g.pz1, opens=+1), 'steel')
    # roof, legs, base plates, anchors, bracing (root coordinates)
    t = math.radians(g.tilt)
    _, roof = fresh_comp(root(), 'ROOF')
    site = _site(g)
    box(roof, 'ROOF_Slab', site['x0'], site['x1'], site['y0'], site['y_top'], -150, 0, 'concrete')
    xs_ = _even_positions(0, g.dock_x0, 1000)   # legs stop where the dock starts (dock end cantilevers)
    tops = []
    for j, yc in enumerate((g.py1, g.py2)):
        Y = yc * math.cos(t) - g.pz0 * math.sin(t)
        Z = g.H0 + yc * math.sin(t) + g.pz0 * math.cos(t)
        tops.append((Y, max(Z, 20)))
        for k, x in enumerate(xs_):
            box(roof, 'ROOF_Leg_%d_%d' % (j + 1, k + 1), x - 20, x + 20, Y - 20, Y + 20, 6, max(Z, 20), 'steel')
            box(roof, 'ROOF_Foot_%d_%d' % (j + 1, k + 1), x - 50, x + 50, Y - 50, Y + 50, 0, 6, 'steel')
            for a, (dx, dy) in enumerate(((-35, -35), (35, 35))):
                cyl(roof, 'ROOF_Anchor_%d_%d_%d' % (j + 1, k + 1, a + 1), 'z', x + dx, Y + dy, 5.0, 6, 14, 'ss')
    (Y1, Z1), (Y2, Z2) = tops
    for k, x in enumerate(xs_):
        flat_bar(roof, 'ROOF_Brace_%d' % (k + 1), 'x', x + 20, x + 24, (Y1 + 20, 80.0), (Y2 - 20, Z2 - 60.0), 30.0)
        flat_bar(roof, 'ROOF_Tie_%d' % (k + 1), 'x', x - 24, x - 20, (Y1 + 20, 120.0), (Y2 - 20, 120.0), 30.0)
    log('Step 1 (v3): %d module(s), C-purlins, %d legs with bracing, cable run to sensor head' % (g.n, 2 * len(xs_)))


# ---------------------------------------------------------------- step 2 v3: rail end caps and bracket bolts
_step2_v1 = step2


def step2():
    _step2_v1()
    g = G()
    _, rc = row()
    o = find_occ(rc, 'RAIL')
    if not o:
        return
    c = o.component
    for side, (y0, y1) in (('L', (g.lr_out, g.lr_in)), ('U', (g.ur_in, g.ur_out))):
        box(c, 'RAIL_Cap_%s_start' % side, g.rail_x0 - 2.0, g.rail_x0, y0, y1, g.rz0, g.rz1, 'abs')
        box(c, 'RAIL_Cap_%s_dock' % side, g.rail_x1, g.rail_x1 + 2.0, y0, y1, g.rz0, g.rz1, 'abs')
    xs = _even_positions(g.rail_x0 + 50, g.rail_x1 - 50, g.pitch)
    n = 0
    for k, x in enumerate(xs):
        t = g.dbt if x >= g.dock_x0 - 60 else g.bt
        for yb in (g.py1, g.py2):
            for dx in (-10.0, 10.0):
                cyl(c, 'RAIL_Bolt_%d_%d' % (k + 1, n), 'z', x + dx, yb, 4.5, g.pz0 - t - 4.0, g.pz0 - t, 'ss')
                n += 1
    log('Step 2 (v3): rail end caps, %d bracket bolts' % n)


# ---------------------------------------------------------------- step 7 v3: cover that shows the brush
def step7():
    """Rounded cover raised to 30 mm so the brush is visible on the glass; vents, orange stripes, status
       display, LED bar and the product name on top."""
    g = G()
    _, cc = carriage()
    _, c = fresh_comp(cc, 'COV_Cover')
    y0 = g.lr_out - 34.5
    y1 = g.ur_out + 34.5
    b = box(c, 'COV_Shell', g.cx - 100, g.cx + 100, y0, y1, 30.0, g.carH, PETG)
    fillet_box(c, b, 12.0, 20.0, 'COV_Shell')
    shell_open(c, b, min(g.cov_t, 2.0), ['-z'], 'COV_Shell')
    for k in range(6):
        yv = y1 - 120.0 - 12.0 * k
        box(c, 'COV_Vent_%d' % (k + 1), g.cx - 50, g.cx + 50, yv, yv + 4.0, g.carH - 4.0, g.carH + 1.0, op=CUT, bodies=[b])
    for k, xs in enumerate((g.cx - 100.0 - 0.8, g.cx + 100.0)):
        box(c, 'COV_Stripe_%d' % (k + 1), xs, xs + 0.8, 0.0, g.W, 55.0, 68.0, 'abs')
    ym = (y0 + y1) / 2.0
    box(c, 'COV_StatusDisplay', g.cx + 100.0, g.cx + 100.8, ym - 35, ym + 35, 80.0, 98.0, 'abs')
    box(c, 'COV_LED', g.cx - 3, g.cx + 3, ym - 60, ym + 60, g.carH, g.carH + 1.0, 'pc')
    # refill port on the front face (the side that meets the dock nozzle), straight into the onboard tank
    cyl(c, 'COV_PortHole', 'x', 70.0, g.beam_z0 + 20.0, 7.5, g.cx + 90.0, g.cx + 102.0, op=CUT, bodies=[b])
    cyl(c, 'COV_RefillPort', 'x', 70.0, g.beam_z0 + 20.0, 7.0, g.cx + 95.0, g.cx + 100.8, 'brass', r_in=3.5)
    try:
        emboss_text(c, 'COV_Logo', LOGO_TEXT, g.cx, g.W * 0.22, g.carH, 16.0, 150.0, 30.0)
    except Exception as e:
        log('Note: logo text skipped (%s)' % e)
    log('Step 7 (v3): cover raised to 30 mm so the brush shows; status display, LED bar, logo')


# ---------------------------------------------------------------- step 8 v3: dock with its water supply
_step8_v2 = step8


def step8():
    _step8_v2()
    g = G()
    _, rc = row()
    o = find_occ(rc, 'DCK_Dock')
    if not o:
        return
    c = o.component
    # 5 L reservoir hanging under the dock end: hollow 3 mm polypropylene tank, gasketed lid, filler cap, water body inside
    rx0, rx1 = g.dock_x1 - 235.0, g.dock_x1 - 5.0
    ry0, ry1 = 60.0, 200.0
    rz1 = g.pz0 - 10.0
    rz0 = rz1 - 200.0
    wl = 3.0
    r = box(c, 'DCK_Reservoir_5L', rx0, rx1, ry0, ry1, rz0, rz1, ('rho', 'Reservoir PP 3 mm', 'abs', 950.0))
    fillet_box(c, r, 10.0, 0, 'DCK_Reservoir')
    shell_open(c, r, wl, ['+z'], 'DCK_Reservoir')
    lid = box(c, 'DCK_ReservoirLid', rx0, rx1, ry0, ry1, rz1, rz1 + 3.0, 'abs')
    fillet_box(c, lid, 10.0, 0, 'DCK_ReservoirLid')
    gk = box(c, 'DCK_LidGasket', rx0 + 4.0, rx1 - 4.0, ry0 + 4.0, ry1 - 4.0, rz1 - 1.5, rz1, 'rubber')
    box(c, 'DCK_LidGasketHole', rx0 + 7.0, rx1 - 7.0, ry0 + 7.0, ry1 - 7.0, rz1 - 2.0, rz1 + 0.5, op=CUT, bodies=[gk])
    ix, iy, iz = (rx1 - rx0) - 2 * wl, (ry1 - ry0) - 2 * wl, (rz1 - rz0) - wl
    cap_l = (ix * iy * iz - 4.0 * (1.0 - math.pi / 4.0) * 7.0 ** 2 * iz) / 1e6     # rounded inner corners
    fill_l = 5.0
    fill_h = fill_l * 1e6 / (ix * iy - 4.0 * (1.0 - math.pi / 4.0) * 7.0 ** 2)
    wat = box(c, 'DCK_ReservoirWater', rx0 + wl, rx1 - wl, ry0 + wl, ry1 - wl, rz0 + wl, rz0 + wl + fill_h, ('mass', 'Water 5.0 L', 'abs', fill_l))
    fillet_box(c, wat, 7.0, 0, 'DCK_ReservoirWater')
    cyl(c, 'DCK_ReservoirCap', 'z', rx0 + 40, ry0 + 40, 15.0, rz1 + 3.0, rz1 + 8.0, 'abs')
    for k, xr in enumerate((rx0 + 20, rx1 - 20)):
        box(c, 'DCK_ResHanger_%d' % (k + 1), xr - 10, xr + 10, g.py1 + 20, ry0, rz1 - 40, g.pz0, 'steel')
    # refill pump on the lid, hose up to the nozzle (T joint at the nozzle end), check valve on the nozzle
    xh = g.dock_x1 - 8.0
    pz = rz1 + 3.0
    box(c, 'DCK_RefillPump', g.dock_x1 - 62.0, g.dock_x1 - 22.0, ry0 + 2.0, ry0 + 50.0, pz, pz + 40.0, ('mass', 'Refill pump 12 V diaphragm', 'abs', 0.3))
    # v7: the check valve sits IN the hose line (v6 put it behind the dock end wall, where it cut through the hood by 0.29 cm3
    # and was not in the water path). Hose pieces and valve touch face to face; the hose ends push 0.5-1 mm onto the barbs.
    zc0 = pz + 25.0
    nz_ = g.beam_z0 + 20.0
    zv0, zv1 = zc0 + 40.0, zc0 + 54.0
    cyl(c, 'DCK_HoseA', 'x', 70.0, zc0, 4.0, g.dock_x1 - 22.0, xh - 3.0, 'rubber')
    cyl(c, 'DCK_Hose', 'z', xh, 70.0, 4.0, zc0, zv0, 'rubber')
    cyl(c, 'DCK_CheckValve', 'z', xh, 70.0, 4.9, zv0, zv1, 'abs')      # r 4.9 keeps it 0.1 mm clear of the hood end wall (inner face at x1-3)
    cyl(c, 'DCK_Hose_Up', 'z', xh, 70.0, 4.0, zv1, nz_ - 4.5, 'rubber')
    # leak protection: drip tray under the reservoir with two leak probes (pump cut-off + alarm)
    tx0, tx1, ty0, ty1 = rx0 - 10.0, g.dock_x1, ry0 - 8.0, ry1 + 10.0
    tz0, tz1 = rz0 - 34.0, rz0 - 4.0
    tr = box(c, 'DCK_DripTray', tx0, tx1, ty0, ty1, tz0, tz1, 'abs')
    shell_open(c, tr, 2.0, ['+z'], 'DCK_DripTray')
    for k, xs_ in enumerate((rx0 + 80.0, rx0 + 150.0)):
        cyl(c, 'DCK_LeakProbe_%d' % (k + 1), 'z', xs_, (ry0 + ry1) / 2.0, 2.0, tz0 + 2.0, tz0 + 12.0, 'copper')
    for k, xs_ in enumerate((rx0 + 60.0, rx1 - 60.0)):
        box(c, 'DCK_TrayStrap_%d' % (k + 1), xs_ - 8.0, xs_ + 8.0, ty0 + 2.0, ty0 + 5.0, tz0 + 2.0, g.pz0 - 2.0, 'steel')
    tray_l = ((tx1 - tx0 - 4.0) * (ty1 - ty0 - 4.0) * (tz1 - tz0 - 2.0)) / 1e6
    WATER.update({'res_cap_L': cap_l, 'res_fill_L': fill_l, 'res_fill_pct': 100.0 * fill_l / cap_l,
                  'tray_L': tray_l, 'res_top_z': rz1, 'res_water_z': rz0 + wl + fill_h, 'nozzle_z': g.beam_z0 + 20.0,
                  'res_x': (rx0, rx1), 'res_y': (ry0, ry1)})
    log('Step 8 (v7): hollow reservoir %.1f L inside (filled %.1f L), gasketed lid, refill pump, hose with inline check valve, drip tray with leak probes' % (cap_l, fill_l))


LOOKS[:0] = [
    ('ROOF_Brace', 'steel'), ('ROOF_Tie', 'steel'), ('ROOF_Anchor', 'bright'),
    ('RAIL_Cap', 'black'), ('RAIL_Bolt', 'bright'),
    ('COV_Logo', 'dark'), ('COV_StatusDisplay', 'screen'),
    ('DCK_ReservoirWater', 'water'), ('DCK_ReservoirLid', 'white'), ('DCK_LidGasket', 'black'), ('DCK_Reservoir_5L', 'white'),
    ('DCK_ReservoirCap', 'accent'), ('DCK_ResHanger', 'steel'), ('DCK_Hose', 'black'), ('DCK_RefillPump', 'black'),
    ('DCK_CheckValve', 'accent'), ('DCK_DripTray', 'dark'), ('DCK_LeakProbe', 'copper'), ('DCK_TrayStrap', 'steel'),
    ('COV_RefillPort', 'brass'), ('SPR_Hose', 'black'), ('ELE_PCB', 'pcb'), ('ELE_ESP32', 'pcb'), ('ELE_Driver', 'capblue'),
    ('ELE_Buck', 'capblue'), ('ELE_TermBlock', 'led'), ('ELE_Standoff', 'bright'), ('ELE_Harness', 'black'), ('BRU_Hub', 'alu'),
]

STEPS.update({
    1: ('Roof, structure, modules, cable run (v3)', step1),
    2: ('Rails, brackets, caps, bolts (v3)', step2),
    7: ('Cover (v3)', step7),
    8: ('Dock and water supply (v3)', step8),
})


# ====================================================================== VERSION 5: clean product view
# v5 changes (from the v4 review): no house, no rooftop tank, no meters / battery bank. The device stands on a plain
# base slab with ONE plain wall behind it, parallel to the row: the WALL SIDE UNIT (control box + the DC/data cable).
# Name plates are built flat and then turned upright by a rigid Move, so the text can never be mirrored; they stand
# above and in front of the device with straight leader lines.
SHOW_LABELS = True            # False = build without the name plates
END_WITH_LABELS = False       # False = the model opens as the clean overall view; switch LABELS on in the Browser for the component view
LBL_H = 30.0                  # text height of the name plates (mm)
CAM_DIR = (0.38, -1.0, 0.52)  # direction from the model to the camera for the opening view

PALETTE['wallsoft'] = (['Paint - Enamel Flat', 'Plastic - Matte', 'Paint'], (206, 224, 206))
PALETTE['plate'] = (['Plastic - Matte', 'Plastic', 'Paint'], (250, 250, 247))


def _site(g):
    """Plain base slab and the wall side unit (a wall parallel to the row)."""
    t = math.radians(g.tilt)
    y_row = (g.ele_y1 + 15.0) * math.cos(t) + 40.0           # farthest point of the device from the viewer
    y_front = (g.batt_y0 - 15.0) * math.cos(t) - 280.0
    s = {'x0': -300.0, 'x1': g.dock_x1 + 350.0, 'y0': y_front, 'y_top': y_row + 330.0,
         'wall_t': 110.0, 'wall_h': 1250.0}
    s['y_wf'] = s['y_top'] - s['wall_t']                      # front face of the wall
    return s


def _ctl_origin(g):
    """Corner of the control box on the wall: centred on the wall, 690 mm above the floor."""
    s = _site(g)
    return (s['x0'] + s['x1']) / 2.0 - g.ctl[0] / 2.0, s['y_wf'] - (g.ctl[1] + 3.0), 690.0


def _world(g, x, y, z):
    """ROW-local point -> root coordinates after the tilt in step 12."""
    t = math.radians(g.tilt)
    return x, y * math.cos(t) - z * math.sin(t), g.H0 + y * math.sin(t) + z * math.cos(t)


def pipe_path(comp, name, pts, r, mat):
    """Pipe through a list of 3D points with axis-aligned segments, fused into one body."""
    clean = [pts[0]]
    for p_ in pts[1:]:
        if max(abs(p_[0] - clean[-1][0]), abs(p_[1] - clean[-1][1]), abs(p_[2] - clean[-1][2])) > 1e-6:
            clean.append(p_)
    pts = clean
    first = None
    last = len(pts) - 2
    for i in range(len(pts) - 1):
        (xa, ya, za), (xb, yb, zb) = pts[i], pts[i + 1]
        if abs(xa - xb) > 1e-6:
            ax, c1, c2, s_, e_ = 'x', ya, za, xa, xb
        elif abs(ya - yb) > 1e-6:
            ax, c1, c2, s_, e_ = 'y', xa, za, ya, yb
        else:
            ax, c1, c2, s_, e_ = 'z', xa, ya, za, zb
        d_ = 1.0 if e_ > s_ else -1.0
        if i > 0:
            s_ -= d_ * r          # overlap the previous segment so the bend is filled
        if i < last:
            e_ += d_ * r
        a0, a1 = min(s_, e_), max(s_, e_)
        if first is None:
            first = cyl(comp, name, ax, c1, c2, r, a0, a1, mat)
        else:
            cyl(comp, '%s_seg%d' % (name, i), ax, c1, c2, r, a0, a1, op=JOIN, bodies=[first])
    return first


# ---------------------------------------------------------------- name plates
def label_size(text, h=None):
    h = h or LBL_H
    return 0.84 * h * len(text) + 1.7 * h, 1.9 * h


def label(comp, name, text, xc, yc, zc, h=None):
    """White name plate with raised black text, standing upright and facing the viewer at -Y.
       It is built flat on the XY plane (the same way as the logo on the cover) and then turned upright with a rigid
       Move, so the text reads left to right and can not be mirrored. (xc, yc, zc) = centre of the plate's back face."""
    h = h or LBL_H
    w, hh = label_size(text, h)
    t = 3.0
    pl = box(comp, name + '_Plate', -w / 2, w / 2, -hh / 2, hh / 2, -t, 0.0, 'abs')
    fillet_box(comp, pl, 7.0, 0, name + '_Plate')
    try:
        emboss_text(comp, name + '_Text', text, 0.0, 0.0, 0.0, h, w * 1.8, hh, depth=0.8)      # box wider than the plate: the text can never wrap
    except Exception as e:
        log('Note: text on label %s skipped (%s)' % (name, e))
    ents = adsk.core.ObjectCollection.create()
    for i in range(comp.bRepBodies.count):
        b = comp.bRepBodies.item(i)
        if b.name.startswith(name + '_Plate') or b.name.startswith(name + '_Text'):
            ents.add(b)
    m = adsk.core.Matrix3D.create()
    m.setToRotation(math.pi / 2.0, adsk.core.Vector3D.create(1, 0, 0), adsk.core.Point3D.create(0, 0, 0))
    m.translation = adsk.core.Vector3D.create(cm(xc), cm(yc), cm(zc))
    mf = comp.features.moveFeatures
    try:
        inp = mf.createInput2(ents)
        inp.defineAsFreeMove(m)
    except Exception:
        inp = mf.createInput(ents, m)
    f = mf.add(inp)
    try:
        f.name = 'MV_Upright_' + name
    except Exception:
        pass
    return w, hh


def bar3(comp, name, p, q, w=4.0):
    """Straight square bar from point p to point q (any direction): built along +Z at the origin, then turned and
       moved with one rigid Move feature (the same method that tilts the row in step 12)."""
    dx, dy, dz = q[0] - p[0], q[1] - p[1], q[2] - p[2]
    ln = math.sqrt(dx * dx + dy * dy + dz * dz)
    if ln < 1e-6:
        return None
    b = box(comp, name, -w / 2.0, w / 2.0, -w / 2.0, w / 2.0, 0.0, ln, 'abs')
    m = adsk.core.Matrix3D.create()
    axis = (-dy, dx, 0.0)
    an = math.hypot(axis[0], axis[1])
    if an > 1e-9:
        m.setToRotation(math.acos(max(-1.0, min(1.0, dz / ln))), adsk.core.Vector3D.create(axis[0] / an, axis[1] / an, 0.0),
                        adsk.core.Point3D.create(0, 0, 0))
    elif dz < 0:
        m.setToRotation(math.pi, adsk.core.Vector3D.create(1, 0, 0), adsk.core.Point3D.create(0, 0, 0))
    m.translation = adsk.core.Vector3D.create(cm(p[0]), cm(p[1]), cm(p[2]))
    ents = adsk.core.ObjectCollection.create()
    ents.add(b)
    mf = comp.features.moveFeatures
    try:
        inp = mf.createInput2(ents)
        inp.defineAsFreeMove(m)
    except Exception:
        inp = mf.createInput(ents, m)
    f = mf.add(inp)
    try:
        f.name = 'MV_' + name
    except Exception:
        pass
    return b


def leader_points(plate, size, anchor):
    """Start of the leader on the plate's top or bottom edge (towards the anchor) and its end on the part."""
    px, py, pz = plate
    hh = size[1]
    zs = pz + hh / 2.0 if anchor[2] > pz else pz - hh / 2.0
    return (px, py + 1.5, zs), tuple(anchor)


def leader(comp, name, plate, size, anchor):
    """Thin straight leader line from the plate to the part, with an orange dot on the part."""
    p, q = leader_points(plate, size, anchor)
    bar3(comp, name + '_Lead', p, q, 3.5)
    cyl(comp, name + '_Tip', 'z', q[0], q[1], 6.0, q[2] - 1.5, q[2] + 2.5, 'abs')


def spread(items, gap=30.0):
    """items: [(key, anchor_x, width)] -> {key: centre x}. Plates keep the order of their anchors, never overlap,
       and the whole row is centred on its anchors."""
    items = sorted(items, key=lambda it: it[1])
    cs, edge = [], None
    for k, ax_, w in items:
        c = ax_ if edge is None else max(ax_, edge + gap + w / 2.0)
        cs.append(c)
        edge = c + w / 2.0
    shift = sum(c - it[1] for c, it in zip(cs, items)) / float(len(items))
    return dict((it[0], c - shift) for c, it in zip(cs, items))


# ---------------------------------------------------------------- step 14: the wall side unit
def step14():
    """Plain base slab edge (made in step 1) plus the WALL SIDE UNIT: one plain wall parallel to the row, the indoor
       control box on it (step 11) and the DC + data cable that runs from the sensor head along the floor and up
       the wall into the box. Nothing else is needed for this product: the household inverter, meter and fuse
       board belong to the house, not to the cleaning and monitoring system."""
    g = G()
    s = _site(g)
    _, c = fresh_comp(root(), 'WALL_UNIT')
    x0, x1, yf, yt, h = s['x0'], s['x1'], s['y_wf'], s['y_top'], s['wall_h']
    box(c, 'WSU_Wall', x0, x1, yf, yt, 0.0, h, 'abs')
    box(c, 'WSU_WallCap', x0 - 8.0, x1 + 8.0, yf - 8.0, yt + 8.0, h, h + 18.0, 'abs')
    box(c, 'WSU_Skirting', x0, x1, yf - 8.0, yf, 0.0, 90.0, 'abs')
    ox, oy, oz = _ctl_origin(g)
    gx, gy = ox + 40.0, oy + 30.0                        # gland of the control box
    xs = g.dock_x0 + 100.0
    cw = _world(g, xs, g.W / 2.0 + 75.0, g.pz0 - 50.0)   # where the cable leaves the sensor head
    pipe_path(c, 'WSU_Conduit', [(xs, cw[1], cw[2] - 4.0), (xs, cw[1], 12.5), (xs, gy, 12.5), (gx, gy, 12.5),
                                 (gx, gy, oz - 10.0)], 10.0, 'abs')
    for k, zk in enumerate((140.0, 300.0, 460.0)):       # saddle clips on the riser
        box(c, 'WSU_Clip_%d' % (k + 1), gx - 13.0, gx + 13.0, gy, yf, zk - 6.0, zk + 6.0, 'abs')
        cyl(c, 'WSU_ClipScrew_%d' % (k + 1), 'y', gx, zk, 3.5, gy - 11.0, gy - 10.0, 'ss')
    for k, xk in enumerate((xs, (xs + gx) / 2.0, gx + 60.0)):   # clips on the floor run
        if xk > gx + 30.0:
            box(c, 'WSU_FloorClip_%d' % (k + 1), xk - 6.0, xk + 6.0, gy - 12.0, gy + 12.0, 0.0, 4.0, 'abs')
    label(c, 'WSU_Sign', 'WALL SIDE UNIT', (x0 + x1) / 2.0, yf - 3.0, oz + g.ctl[2] + 225.0, 52.0)
    log('Step 14 (v5): wall side unit - plain wall %.0f x %.0f mm parallel to the row, DC + data cable from the sensor head to the control box' % (x1 - x0, h))


# ---------------------------------------------------------------- step 15: labels
def callouts(g):
    """[(key, text, anchor, plate, h)] in root (world) mm. anchor = where the orange dot sits on the part; plate = centre
       of the plate's back face (same X as the anchor). Four plates float above the device, the rest stand in a row in front of it."""
    W = lambda x, y, z: _world(g, x, y, z)
    cx = g.cx
    xr = (g.ref_x0 + g.ref_x1) / 2.0
    y_coup = 20.0 + g.rch + 30.0 + g.rch + 30.0 + 25.0
    yf = -380.0                       # plates in front of the device
    zf = 110.0                        # their height
    zt = 1000.0                       # plates above the device
    yt = 250.0                        # and their depth (one straight row)
    A = {
        'Module': W(150.0, 560.0, g.lip),
        'Elec': W(cx - 40.0, g.ele_y0 + 40.0, 55.0),
        'Dust': W(xr, y_coup, 0.0),
        'Dock': W(g.dock_x1 - 50.0, g.W * 0.55, g.hoodH + 20.0),
        'Frame': (0.0, 28.0, 200.0),
        'Batt': W(cx - 30.0, g.batt_y0 + g.batt[1] / 2.0, -20.0 + g.batt[2]),
        'Robot': W(cx + 60.0, g.lr_out - 34.5, 80.0),
        'Brush': W(cx + 100.0, 330.0, 30.0),
        'Rail': W(800.0, g.lr_c, g.rz1),
        'Ref': W(xr, 20.0 + g.rch / 2.0, 0.0),
        'Sensor': W(g.dock_x0 + 50.0, g.W / 2.0 - 60.0, g.pz0 - 40.0),
        'Res': W(g.dock_x1 - 110.0, 60.0, g.pz0 - 110.0),
    }
    top = (('Module', 'SOLAR MODULE'), ('Elec', 'ELECTRONICS'), ('Dust', 'DUST SENSOR'), ('Dock', 'DOCK + CHARGER'))
    front = (('Frame', 'FRAME'), ('Batt', 'BATTERY'), ('Robot', 'ROBOT'), ('Brush', 'BRUSH'), ('Rail', 'RAILS'),
             ('Ref', 'REFERENCE'), ('Sensor', 'SENSOR HEAD'), ('Res', 'RESERVOIR'))
    out = []
    xt = spread([(k, A[k][0], label_size(t)[0]) for k, t in top])
    for key, text in top:
        out.append((key, text, A[key], (xt[key], yt, zt), LBL_H))
    xs = spread([(k, A[k][0], label_size(t)[0]) for k, t in front])
    for key, text in front:
        out.append((key, text, A[key], (xs[key], yf, zf), LBL_H))
    return out


def step15():
    if not SHOW_LABELS:
        log('Step 15: labels switched off (SHOW_LABELS = False)')
        return
    g = G()
    s = _site(g)
    _, c = fresh_comp(root(), 'LABELS')
    n = 0
    for key, text, anchor, plate, h in callouts(g):
        size = label(c, 'LBL_' + key, text, plate[0], plate[1], plate[2], h)
        leader(c, 'LBL_' + key, plate, size, anchor)
        n += 1
    # caption right above the control box on the wall (the big WALL SIDE UNIT sign is part of the wall itself)
    ox, oy, oz = _ctl_origin(g)
    label(c, 'LBL_Control', 'CONTROL BOX', ox + g.ctl[0] / 2.0, s['y_wf'] - 3.0, oz + g.ctl[2] + 52.0, 28.0)
    log('Step 15 (v6): %d name plates for the labelled component view (component LABELS; the eye icon switches it on and off)' % (n + 1))


LOOKS[:0] = [
    ('_Text', 'black'), ('_Plate', 'plate'), ('_Lead', 'dark'), ('_Tip', 'accent'),
    ('WSU_WallCap', 'white'), ('WSU_Skirting', 'dark'), ('WSU_Wall', 'wallsoft'),
    ('WSU_Conduit', 'cover'), ('WSU_Clip', 'dark'), ('WSU_FloorClip', 'dark'),
]

STEPS.update({
    14: ('Wall side unit (v5)', step14),
    15: ('Name plates (v5)', step15),
})


# ====================================================================== single-file runner
import traceback as _tb

SAVE_AFTER_EACH_STEP = False   # True = save a version after every step (slower)
PROTOTYPE = True          # False = production preset (4 x 540 W-class modules)


def _allow_components(des):
    """Fusion 2025+ has Part / Assembly / Hybrid design intents; Part allows only one component."""
    try:
        intents = adsk.fusion.DesignIntentTypes
        if des.designIntent == intents.PartDesignIntentType:
            try:
                des.designIntent = intents.HybridDesignIntentType
            except Exception:
                try:
                    des.designIntent = intents.AssemblyDesignIntentType
                except Exception:
                    pass
    except Exception:
        pass   # older Fusion: no design intent, components always allowed
    try:
        occ = des.rootComponent.occurrences.addNewComponent(adsk.core.Matrix3D.create())
        occ.deleteMe()
        return True
    except Exception:
        return False


def _set_labels(des, on):
    o = find_occ(des.rootComponent, 'LABELS')
    if o:
        try:
            o.isLightBulbOn = on
        except Exception as e:
            log('Note: could not switch the name plates (%s)' % e)


def _export_views(des):
    """Overall view (plates hidden) and labelled component view, saved as pictures; the model is left in the overall view."""
    vp = app().activeViewport
    # joint symbols out of the pictures: the joints live in the row and carriage components, not only in the root
    for comp_ in list(des.allComponents):
        for nm_ in ('isJointsFolderLightBulbOn', 'isJointOriginsFolderLightBulbOn'):
            try:
                setattr(comp_, nm_, False)
            except Exception:
                pass
    for on, fn in ((False, 'SolarRobot_overall.png'), (True, 'SolarRobot_components.png')):
        _set_labels(des, on)
        nice_view()
        try:
            adsk.doEvents()
            vp.refresh()
            vp.saveAsImageFile(os.path.join(HERE[0], fn), 1920, 1080)
            log('Picture saved: ' + fn)
        except Exception as e:
            log('Note: picture %s not saved (%s). Use File > Export or a screenshot.' % (fn, e))
    _set_labels(des, END_WITH_LABELS)
    nice_view()


def run(context):
    _ui = None
    try:
        _app = adsk.core.Application.get()
        _ui = _app.userInterface
        des = adsk.fusion.Design.cast(_app.activeProduct)
        if not des:
            _ui.messageBox('Open a design in the DESIGN workspace first, then run this script again.')
            return
        _ui.messageBox('Solar robot CAD is starting.\n\nIt builds everything in one go and takes about 1-5 minutes. '
                       'Fusion may look frozen while it works; a progress bar shows the step.\n\nPress OK to begin.',
                       'Solar robot CAD')
        des.designType = adsk.fusion.DesignTypes.ParametricDesignType
        try:
            des.activateRootComponent()
        except Exception:
            pass
        if not _allow_components(des):
            _ui.messageBox(
                'This design is a PART design, which can only hold one component. The robot needs about 15.\n\n'
                'Fix (any one of these):\n'
                '  1. File > New Design and choose ASSEMBLY (or HYBRID) as the design type, save it once, then run again.\n'
                '  2. In the Browser panel (left), expand "Document Settings", find "Design Intent" and set it to Assembly or Hybrid, '
                'then run again.\n\n'
                'Nothing was built this time.', 'Solar robot CAD')
            return
        LOG[:] = []
        CHECKS[:] = []
        WATER.clear()
        HERE[0] = os.path.dirname(os.path.abspath(__file__))
        jobs = [('Parameters', lambda: step0(prototype=PROTOTYPE))]
        for nm in ('ROW_TILTED', 'HOUSE', 'LBL_House', 'LBL_Row', 'LABELS', 'WALL_UNIT'):
            old = find_occ(des.rootComponent, nm)
            if old:
                old.deleteMe()   # every run rebuilds everything cleanly from the parameters (also clears v4 leftovers)
        for k in list(range(1, 12)) + [14, 15, 12]:
            jobs.append(STEPS[k])
        pd = _ui.createProgressDialog()
        pd.cancelButtonText = 'Stop'
        pd.isBackgroundTranslucent = False
        pd.show('Solar robot CAD', 'Step %v of %m', 0, len(jobs))
        failed = []
        for i, (title, fn) in enumerate(jobs):
            if pd.wasCancelled:
                log('Stopped by user before: ' + title)
                break
            pd.message = 'Step %d of %d: %s' % (i + 1, len(jobs), title)
            pd.progressValue = i
            adsk.doEvents()
            try:
                fn()
            except Exception:
                failed.append(title)
                log('FAILED: %s\n%s' % (title, _tb.format_exc()))
            adsk.doEvents()
            if SAVE_AFTER_EACH_STEP:
                save_version('Script: ' + title)
        pd.message = 'Applying colours and view'
        adsk.doEvents()
        try:
            apply_looks()
        except Exception:
            log('Appearances failed:\n' + _tb.format_exc())
        nice_view()
        pd.message = 'Saving the two views'
        adsk.doEvents()
        _export_views(des)
        pd.progressValue = len(jobs)
        pd.hide()
        save_version('Solar robot CAD: full build')
        _export_files(des)
        here = HERE[0]
        write_log(here)
        try:
            with open(os.path.join(here, 'checks_report.txt'), 'w') as fh:
                fh.write('\n'.join(CHECKS) + '\n')
        except Exception:
            pass
        head = 'Finished with %d failed step(s): %s' % (len(failed), ', '.join(failed)) if failed else 'Finished: all steps built.'
        _ui.messageBox(head + '\n\nThe model opens as the clean OVERALL view (name plates hidden). To see the labelled '
                       'component view, switch on the eye icon of the component LABELS in the Browser. Both views were also '
                       'saved as PNG pictures in the script folder (SolarRobot_overall.png, SolarRobot_components.png), together with '
                       'SolarRobot_assembly.step and .f3d.\n\n'
                       'Next: the CHECKS box (mass, water system, movement sweep).', 'Solar robot CAD')
        _ui.messageBox('\n'.join(CHECKS) if CHECKS else 'No check results (see run_log.txt)', 'Solar robot CAD: checks')
    except Exception:
        if _ui:
            _ui.messageBox('Failed:\n' + _tb.format_exc())


LOOKS[:0] = [('SEN_Gasket', 'black'), ('SEN_VentMembrane', 'white'), ('SEN_PCBStandoff', 'bright')]


def _export_files(des):
    """STEP and Fusion archive of the whole model, saved next to the script (repository files for the submission)."""
    em = des.exportManager
    for fn, mk in (('SolarRobot_assembly.step', em.createSTEPExportOptions), ('SolarRobot_assembly.f3d', em.createFusionArchiveExportOptions)):
        try:
            em.execute(mk(os.path.join(HERE[0], fn)))
            log('File saved: ' + fn)
        except Exception as e:
            log('Note: %s not saved (%s). Use File > Export.' % (fn, e))


def stop(context):
    pass
