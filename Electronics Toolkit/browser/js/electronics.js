const PI = Math.PI;
const COLORS = ['Black','Brown','Red','Orange','Yellow','Green','Blue','Violet','Grey','White','Gold','Silver'];
const PAINT = ['#101014','#854225','#e33b36','#f88427','#ffe423','#169a55','#3266cc','#9226ba','#85878b','#fff','#c69c37','#b3b9c5'];
const E96 = [100,102,105,107,110,113,115,118,121,124,127,130,133,137,140,143,147,150,154,158,162,165,169,174,178,182,187,191,196,200,205,210,215,221,226,232,237,243,249,255,261,267,274,280,287,294,301,309,316,324,332,340,348,357,365,374,383,392,402,412,422,432,442,453,464,475,487,499,511,523,536,549,562,576,590,604,619,634,649,665,681,698,715,732,750,768,787,806,825,845,866,887,909,931,953,976];
const UNITS = {
  V:[['V',1],['mV',1e-3],['kV',1e3]],
  A:[['A',1],['mA',1e-3],['µA',1e-6]],
  ohm:[['Ω',1],['kΩ',1e3],['MΩ',1e6],['mΩ',1e-3]],
  W:[['W',1],['mW',1e-3],['kW',1e3],['µW',1e-6]],
  F:[['F',1],['mF',1e-3],['µF',1e-6],['nF',1e-9],['pF',1e-12]],
  Ah:[['Ah',1],['mAh',1e-3]],
  h:[['h',1],['min',1/60],['s',1/3600]],
  Wh:[['Wh',1],['mWh',1e-3],['kWh',1e3]],
  pct:[['%',1]],
  num:[['',1]],
  Hz:[['Hz',1],['kHz',1e3],['MHz',1e6],['GHz',1e9]],
  H:[['H',1],['mH',1e-3],['µH',1e-6],['nH',1e-9]],
  C:[['C',1],['mC',1e-3],['µC',1e-6],['nC',1e-9]],
  J:[['J',1],['mJ',1e-3],['µJ',1e-6],['kJ',1e3]],
  s:[['s',1],['ms',1e-3],['µs',1e-6],['ns',1e-9]],
  S:[['S',1],['mS',1e-3],['µS',1e-6]],
  m:[['m',1],['cm',1e-2],['mm',1e-3],['µm',1e-6],['km',1e3]],
  rho:[['Ω·m',1],['nΩ·m',1e-9]],
  speed:[['m/s',1]],
  VA:[['VA',1],['kVA',1e3]],
  var:[['var',1],['kvar',1e3]],
  tcr:[['ppm/K',1]],
  dens:[['A/m²',1],['A/mm²',1e6]]
};

const finite = n => Number.isFinite(n);
const ok = n => finite(n) && n >= Number.MIN_VALUE;
const fail = error => ({readings:[], error});
const pass = readings => {
  for (const r of readings) {
    if (!finite(r.value) || (r.value < Number.MIN_VALUE && !(r.value === 0 && r.allowZero)))
      return fail('Values out of range.');
  }
  return {readings, error:''};
};
const reading = (label, value, unit, allowZero=false) => ({label, value, unit, allowZero});
const multiplier = i => 10 ** (i === 10 ? -1 : i === 11 ? -2 : i);
const integer = n => Math.floor(n) === n;

export function parseInput(text, factor=1, allowZero=false) {
  if (text == null) return null;
  const raw = String(text).trim().replace(/^\+/, '');
  if (!raw) return null;
  if (!/^[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?$/.test(raw)) throw Error('Enter a valid decimal number.');
  const value = Number(raw);
  if (!finite(value)) throw Error('Values out of range.');
  if (allowZero && value === 0) return 0;
  if (value <= 0) throw Error('Enter positive values.');
  const scaled = value * factor;
  if (!ok(scaled) && !(allowZero && scaled === 0)) throw Error('Values out of range.');
  return scaled;
}

export function formatReading(item) {
  const options = UNITS[item.unit] || UNITS.num;
  let selected = options[0];
  for (const option of options) {
    if (option[1] <= item.value && (selected[1] > item.value || option[1] > selected[1])) selected = option;
  }
  const shown = Number((item.value / selected[1]).toPrecision(6)).toString();
  return selected[0] ? `${shown} ${selected[0]}` : shown;
}

function networks(values, capacitor) {
  if (values[0] == null || values[1] == null) return fail('Enter at least the first two positive values.');
  const present = values.filter(v => v != null);
  const smallest = Math.min(...present);
  const sum = present.reduce((n,v) => n+v, 0);
  const reciprocal = smallest / present.reduce((n,v) => n + smallest/v, 0);
  const unit = capacitor ? 'F' : 'ohm';
  return pass([
    reading('Series', capacitor ? reciprocal : sum, unit),
    reading('Parallel', capacitor ? sum : reciprocal, unit)
  ]);
}

function electrical(v,i,r, powerFirst=false) {
  const readings = [reading('Voltage',v,'V'), reading('Current',i,'A'), reading('Resistance',r,'ohm'), reading('Power',v*i,'W')];
  if (powerFirst) readings.unshift(readings.pop());
  return pass(readings);
}

function powerSolve(values) {
  if (values.filter(v => v != null).length !== 2) return fail('Fill exactly two fields.');
  let [p,v,i,r] = values;
  if (p != null) {
    if (v != null) i = p/v;
    else if (i != null) v = p/i;
    else { v = Math.sqrt(p)*Math.sqrt(r); i = Math.sqrt(p)/Math.sqrt(r); }
  } else if (v != null && r != null) i = v/r;
  else if (i != null && r != null) v = i*r;
  if (r == null) r = v/i;
  return electrical(v,i,r,true);
}

export function calculateSmd(code) {
  const text = String(code || '').trim();
  if (!text || text.length > 4) return fail('Enter a three/four-digit or R-decimal marking.');
  const marker = text.search(/[Rr]/);
  if (marker >= 0) {
    if (text.length < 2 || marker === text.length-1 || text.slice(marker+1).search(/[Rr]/) >= 0)
      return fail('Invalid R-decimal resistor code.');
    let value = 0, place = 1;
    for (let i=0;i<text.length;i++) {
      if (i === marker) continue;
      if (text[i] < '0' || text[i] > '9') return fail('Invalid resistor marking.');
      if (i < marker) value = value*10 + Number(text[i]);
      else { place *= 10; value += Number(text[i]) / place; }
    }
    return pass([reading('Nominal resistance', value, 'ohm', true)]);
  }
  if (text.length !== 3 && text.length !== 4) return fail('Use a three- or four-digit marking.');
  if (![...text].every(ch => ch >= '0' && ch <= '9')) return fail('Invalid resistor marking.');
  const significant = Number(text.slice(0,-1));
  return pass([reading('Nominal resistance', significant * 10 ** Number(text.at(-1)), 'ohm', true)]);
}

const digits = COLORS.slice(0,10);
const firstDigits = COLORS.slice(1,10);
const multipliers = COLORS;
const tolerance = ['Brown','Red','Green','Blue','Violet','Grey','Gold','Silver'];
const coefficients = ['Brown (100)','Red (50)','Orange (15)','Yellow (25)','Blue (10)','Violet (5)'];
const bandFields = (third, withTol, tcr) => {
  const fields = [
    {label:'First digit', initial:'3', choices:firstDigits},
    {label:'Second digit', initial:'7', choices:digits}
  ];
  if (third) fields.push({label:'Third digit', initial:'0', choices:digits});
  fields.push({label:'Multiplier', initial: third ? '1' : '2', choices:multipliers});
  if (withTol) fields.push({label:'Tolerance', initial:'0', choices:tolerance});
  if (tcr) fields.push({label:'Temperature coefficient', initial:'0', choices:coefficients});
  return fields;
};

export const calculators = [
  {id:'ohm', category:'Basic electrical', title:"Ohm's Law", help:'Enter any two positive values. Leave the value you want to calculate blank.', fields:[
    {label:'Voltage', initial:'5', unit:'V', optional:true},
    {label:'Current', initial:'', unit:'A', optional:true},
    {label:'Resistance', initial:'1000', unit:'ohm', optional:true}
  ], compute: values => {
    if (values.filter(v => v != null).length !== 2) return fail('Fill exactly two fields.');
    let [v,i,r] = values;
    if (v == null) v = i*r; else if (i == null) i = v/r; else r = v/i;
    return electrical(v,i,r);
  }},
  {id:'bands', category:'Resistor engineering', title:'Resistor Color Code', help:'Read four bands from left to right. The separated band on the right is the tolerance band.', preview:4, fields:[
    {label:'First digit', initial:'3', choices:firstDigits},
    {label:'Second digit', initial:'7', choices:digits},
    {label:'Multiplier', initial:'2', choices:multipliers},
    {label:'Tolerance', initial:'6', choices:['Brown','Red','Green','Blue','Violet','Grey','Gold','Silver']}
  ], compute: ([a,b,m,t]) => {
    const tols = [1,2,.5,.25,.1,.05,5,10];
    return pass([reading('Resistance', (10*(a+1)+b)*multiplier(m), 'ohm'), reading('Tolerance (±)', tols[t], 'pct')]);
  }},
  {id:'divider', category:'Resistor engineering', title:'Voltage Divider', help:'For an unloaded divider, R1 connects to the input and R2 to ground. Vout = Vin × R2 / (R1 + R2).', fields:[
    {label:'Input voltage', initial:'12', unit:'V'},
    {label:'R1', initial:'1000', unit:'ohm'},
    {label:'R2', initial:'2000', unit:'ohm'}
  ], compute: ([v,a,b]) => pass([reading('Output voltage', v*b/(a+b), 'V')])},
  {id:'led', category:'Resistor engineering', title:'LED Resistor', help:'For one LED in series with a resistor. R = (supply voltage − forward voltage) / current.', fields:[
    {label:'Supply voltage', initial:'5', unit:'V'},
    {label:'LED forward voltage', initial:'2', unit:'V'},
    {label:'LED current', initial:'10', unit:'A', unitIndex:1}
  ], compute: ([v,f,i]) => v <= f ? fail('Supply voltage must exceed the forward voltage.') : pass([
    reading('Resistance', (v-f)/i, 'ohm'), reading('Resistor power', (v-f)*i, 'W')
  ])},
  {id:'resistors', category:'Resistor engineering', title:'Resistor Networks', help:'Enter two to four positive resistances. Series adds resistances. Parallel adds their reciprocals.', fields:[
    {label:'R1', initial:'100', unit:'ohm'}, {label:'R2', initial:'220', unit:'ohm'},
    {label:'R3 (optional)', initial:'', unit:'ohm', optional:true}, {label:'R4 (optional)', initial:'', unit:'ohm', optional:true}
  ], compute: values => networks(values, false)},
  {id:'power', category:'Basic electrical', title:'Electrical Power', help:'Enter exactly two positive values to obtain all four DC quantities using P = V × I and V = I × R.', fields:[
    {label:'Power', initial:'', unit:'W', optional:true}, {label:'Voltage', initial:'12', unit:'V', optional:true},
    {label:'Current', initial:'2', unit:'A', optional:true}, {label:'Resistance', initial:'', unit:'ohm', optional:true}
  ], compute: powerSolve},
  {id:'capacitors', category:'Capacitors and filters', title:'Capacitor Networks', help:'Enter two to four positive capacitances. Parallel adds capacitances. Series adds their reciprocals.', fields:[
    {label:'C1', initial:'100', unit:'F', unitIndex:2}, {label:'C2', initial:'220', unit:'F', unitIndex:2},
    {label:'C3 (optional)', initial:'', unit:'F', unitIndex:2, optional:true}, {label:'C4 (optional)', initial:'', unit:'F', unitIndex:2, optional:true}
  ], compute: values => networks(values, true)},
  {id:'battery', category:'Batteries and charging', title:'Battery Estimator', help:'Estimate nominal stored energy and ideal runtime at constant load current. Actual battery performance varies with conditions.', fields:[
    {label:'Nominal voltage', initial:'3.7', unit:'V'}, {label:'Rated capacity', initial:'3000', unit:'Ah', unitIndex:1},
    {label:'Load current', initial:'500', unit:'A', unitIndex:1}
  ], compute: ([v,c,i]) => pass([reading('Nominal energy', v*c, 'Wh'), reading('Ideal runtime', c/i, 'h'), reading('Load power', v*i, 'W')])},
  {id:'energy', category:'Basic electrical', title:'Energy and Consumption', help:'Energy = electrical power × operating time. Assumes constant average power.', fields:[
    {label:'Power', initial:'100', unit:'W'}, {label:'Operating time', initial:'24', unit:'h'}
  ], compute: ([p,t]) => pass([reading('Energy', p*t, 'Wh'), reading('Energy in joules', p*t*3600, 'J')])},
  {id:'vdrop', category:'Basic electrical', title:'Voltage Drop', help:'For a resistive path, Vdrop = I × R and loss = I²R. Enter the complete path resistance.', fields:[
    {label:'Path resistance', initial:'0.25', unit:'ohm'}, {label:'Current', initial:'2', unit:'A'}
  ], compute: ([r,i]) => pass([reading('Voltage drop', r*i, 'V'), reading('Power loss', r*i*i, 'W')])},
  {id:'conductance', category:'Basic electrical', title:'Conductance', help:'Conductance G = 1/R for a positive resistance.', fields:[
    {label:'Resistance', initial:'1', unit:'ohm', unitIndex:1}
  ], compute: ([r]) => pass([reading('Conductance', 1/r, 'S')])},
  {id:'efficiency', category:'Basic electrical', title:'Efficiency', help:'Efficiency = 100 × output power / input power. Loss is the difference.', fields:[
    {label:'Input power', initial:'100', unit:'W'}, {label:'Output power', initial:'85', unit:'W', allowZero:true}
  ], compute: ([a,b]) => b > a ? fail('Output power cannot exceed input power.') : pass([
    reading('Efficiency', 100*(b/a), 'pct', b===0), reading('Power loss', a-b, 'W', a===b)
  ])},
  {id:'bands3', category:'Resistor engineering', title:'3-Band Resistor', help:'Two significant digits and one multiplier. Without a tolerance band, the nominal tolerance is ±20%.', preview:3, fields:bandFields(false,false,false),
    compute: ([a,b,m]) => pass([reading('Resistance', (10*(a+1)+b)*multiplier(m), 'ohm'), reading('Tolerance (±)', 20, 'pct')])},
  {id:'bands5', category:'Resistor engineering', title:'5-Band Resistor', help:'Three significant digits, multiplier and tolerance.', preview:5, fields:bandFields(true,true,false),
    compute: ([a,b,c,m,t]) => {
      const tols = [1,2,.5,.25,.1,.05,5,10];
      return pass([reading('Resistance', (100*(a+1)+10*b+c)*multiplier(m), 'ohm'), reading('Tolerance (±)', tols[t], 'pct')]);
    }},
  {id:'bands6', category:'Resistor engineering', title:'6-Band Resistor', help:'Three significant digits, multiplier, tolerance and supported temperature coefficient bands.', preview:6, fields:bandFields(true,true,true),
    compute: ([a,b,c,m,t,k]) => {
      const tols = [1,2,.5,.25,.1,.05,5,10], tcrs = [100,50,15,25,10,5];
      return pass([
        reading('Resistance', (100*(a+1)+10*b+c)*multiplier(m), 'ohm'),
        reading('Tolerance (±)', tols[t], 'pct'),
        reading('Temperature coefficient (±)', tcrs[k], 'tcr')
      ]);
    }},
  {id:'smd', category:'Resistor engineering', title:'SMD Resistor Code', help:'Enter a three/four-digit marking or decimal R code such as 103, 4701, 4R7 or R22.', fields:[
    {label:'Marking code', initial:'103', text:true}
  ], computeText: calculateSmd},
  {id:'eia96', category:'Resistor engineering', title:'EIA-96 Resistor', help:'Select the 01–96 index and YAGEO multiplier convention.', fields:[
    {label:'Two-digit index', initial:'68', unit:'num'},
    {label:'Multiplier', initial:'4', choices:['Y (×0.01)','X (×0.1)','A (×1)','B (×10)','C (×100)','D (×1000)','E (×10000)','F (×100000)']}
  ], compute: ([a,b]) => (a < 1 || a > 96 || !integer(a)) ? fail('EIA-96 index must be an integer from 01 to 96.') : pass([
    reading('Nominal resistance', E96[a-1] * 10 ** (b-2), 'ohm')
  ])},
  {id:'tolerance', category:'Resistor engineering', title:'Resistor Tolerance and Rating', help:'Derive resistance range and compare worst-case V²/Rmin with the supplied rating.', fields:[
    {label:'Nominal resistance', initial:'1', unit:'ohm', unitIndex:1},
    {label:'Tolerance', initial:'5', unit:'pct', allowZero:true},
    {label:'Applied voltage', initial:'5', unit:'V', allowZero:true},
    {label:'Rated power', initial:'0.25', unit:'W'}
  ], compute: ([a,b,c,d]) => {
    if (b >= 100) return fail('Tolerance must be less than 100%.');
    const min = a*(1-b/100), loss = c/min*c;
    return pass([
      reading('Minimum resistance', min, 'ohm'), reading('Maximum resistance', a*(1+b/100), 'ohm'),
      reading('Worst-case dissipation', loss, 'W', c===0), reading('Rated power utilization', 100*loss/d, 'pct', c===0)
    ]);
  }},
  {id:'pull', category:'Resistor engineering', title:'Pull-up / Pull-down Resistor', help:'R = voltage across the resistor / permitted current.', fields:[
    {label:'Voltage across resistor', initial:'3.3', unit:'V'}, {label:'Permitted current', initial:'1', unit:'A', unitIndex:1}
  ], compute: ([v,i]) => pass([reading('Resistance', v/i, 'ohm'), reading('Resistor power', v*i, 'W')])},
  {id:'cenergy', category:'Capacitors and filters', title:'Capacitor Charge and Energy', help:'Charge Q = CV; stored energy E = ½CV².', fields:[
    {label:'Capacitance', initial:'100', unit:'F', unitIndex:2}, {label:'Voltage', initial:'12', unit:'V', allowZero:true}
  ], compute: ([c,v]) => pass([reading('Charge', c*v, 'C', v===0), reading('Stored energy', c*v*v/2, 'J', v===0)])},
  {id:'rc', category:'Capacitors and filters', title:'RC Time and Filter Cutoff', help:'Time constant τ = RC; unloaded first-order cutoff frequency fc = 1/(2πRC).', fields:[
    {label:'Resistance', initial:'1', unit:'ohm', unitIndex:1}, {label:'Capacitance', initial:'100', unit:'F', unitIndex:2}
  ], compute: ([r,c]) => pass([reading('Time constant', r*c, 's'), reading('Cutoff frequency', 1/(2*PI*r*c), 'Hz')])},
  {id:'rccharge', category:'Capacitors and filters', title:'RC Charging / Discharging', help:'Ideal series RC: Vcharge = V(1 − exp(−t/RC)); Vdischarge = V exp(−t/RC).', fields:[
    {label:'Resistance', initial:'1', unit:'ohm', unitIndex:1}, {label:'Capacitance', initial:'100', unit:'F', unitIndex:2},
    {label:'Initial / supply voltage', initial:'5', unit:'V'}, {label:'Elapsed time', initial:'100', unit:'s', unitIndex:1, allowZero:true}
  ], compute: ([r,c,v,t]) => {
    const tau = r*c;
    if (!finite(tau) || tau <= 0) return fail('Time constant out of range.');
    return pass([
      reading('Charging voltage', -v*Math.expm1(-t/tau), 'V', t===0),
      reading('Discharging voltage', v*Math.exp(-t/tau), 'V', true),
      reading('Time constant', tau, 's')
    ]);
  }},
  {id:'xc', category:'Capacitors and filters', title:'Capacitive Reactance', help:'Magnitude XC = 1/(2πfC).', fields:[
    {label:'Frequency', initial:'1', unit:'Hz', unitIndex:1}, {label:'Capacitance', initial:'1', unit:'F', unitIndex:2}
  ], compute: ([f,c]) => pass([reading('Capacitive reactance', 1/(2*PI*f*c), 'ohm')])},
  {id:'xl', category:'Inductors and AC', title:'Inductive Reactance', help:'Magnitude XL = 2πfL.', fields:[
    {label:'Frequency', initial:'1', unit:'Hz', unitIndex:1}, {label:'Inductance', initial:'10', unit:'H', unitIndex:1}
  ], compute: ([f,l]) => pass([reading('Inductive reactance', 2*PI*f*l, 'ohm')])},
  {id:'rlc', category:'Inductors and AC', title:'Series RLC Impedance', help:'Z = sqrt(R² + (XL − XC)²).', fields:[
    {label:'Series resistance', initial:'100', unit:'ohm', allowZero:true},
    {label:'Frequency', initial:'1', unit:'Hz', unitIndex:1},
    {label:'Inductance', initial:'10', unit:'H', unitIndex:1},
    {label:'Capacitance', initial:'1', unit:'F', unitIndex:2}
  ], compute: ([r,f,l,c]) => {
    const xl = 2*PI*f*l, xc = 1/(2*PI*f*c), z = Math.hypot(r, xl-xc);
    if (z === 0) return fail('Ideal zero impedance at resonance.');
    return pass([
      reading('Inductive reactance', xl, 'ohm'), reading('Capacitive reactance', xc, 'ohm'),
      reading('Impedance magnitude', z, 'ohm'), reading('Power factor', 100*r/z, 'pct', r===0)
    ]);
  }},
  {id:'resonance', category:'Inductors and AC', title:'LC Resonance', help:'Ideal resonance frequency f0 = 1/(2π√(LC)).', fields:[
    {label:'Inductance', initial:'10', unit:'H', unitIndex:1}, {label:'Capacitance', initial:'100', unit:'F', unitIndex:3}
  ], compute: ([l,c]) => pass([reading('Resonant frequency', 1/(2*PI*Math.sqrt(l)*Math.sqrt(c)), 'Hz')])},
  {id:'wave', category:'Inductors and AC', title:'Frequency and Wavelength', help:'Wavelength = propagation speed / frequency.', fields:[
    {label:'Frequency', initial:'100', unit:'Hz', unitIndex:2}, {label:'Propagation speed', initial:'299792458', unit:'speed'}
  ], compute: ([f,v]) => pass([reading('Wavelength', v/f, 'm'), reading('Period', 1/f, 's')])},
  {id:'rms', category:'Inductors and AC', title:'Sine RMS / Peak', help:'For a zero-offset sine wave, Vrms = Vpeak/√2 and Vpp = 2Vpeak.', fields:[
    {label:'Reference voltage', initial:'12', unit:'V', allowZero:true},
    {label:'Reference type', initial:'0', choices:['RMS','Peak','Peak-to-peak']}
  ], compute: ([a,b]) => {
    const peak = b===0 ? a*Math.SQRT2 : b===1 ? a : a/2;
    return pass([
      reading('RMS voltage', peak/Math.SQRT2, 'V', a===0),
      reading('Peak voltage', peak, 'V', a===0),
      reading('Peak-to-peak voltage', 2*peak, 'V', a===0)
    ]);
  }},
  {id:'acpower', category:'Inductors and AC', title:'AC Power and Power Factor', help:'S = Vrms × Irms, P = S × PF, |Q| = sqrt(S² − P²). Enter PF as a percentage.', fields:[
    {label:'RMS voltage', initial:'230', unit:'V'}, {label:'RMS current', initial:'2', unit:'A'},
    {label:'Power factor', initial:'80', unit:'pct', allowZero:true}
  ], compute: ([v,i,pf]) => {
    if (pf > 100) return fail('Power factor must be from 0 to 100%.');
    const s = v*i, p = pf/100;
    return pass([
      reading('Apparent power', s, 'VA'), reading('Real power', s*p, 'W', pf===0),
      reading('Reactive power magnitude', s*Math.sqrt((1-p)*(1+p)), 'var', pf===100)
    ]);
  }},
  {id:'diode', category:'Semiconductors', title:'Diode / Transistor Dissipation', help:'P = voltage drop × current at the supplied operating point.', fields:[
    {label:'Device voltage drop', initial:'0.7', unit:'V', allowZero:true},
    {label:'Device current', initial:'100', unit:'A', unitIndex:1, allowZero:true}
  ], compute: ([v,i]) => pass([reading('Device power', v*i, 'W', v===0 || i===0)])},
  {id:'zener', category:'Semiconductors', title:'Zener Series Resistor', help:'R = (Vin − Vz)/(Iz + Iload).', fields:[
    {label:'Supply voltage', initial:'12', unit:'V'}, {label:'Zener voltage', initial:'5.1', unit:'V'},
    {label:'Zener current', initial:'5', unit:'A', unitIndex:1}, {label:'Load current', initial:'10', unit:'A', unitIndex:1, allowZero:true}
  ], compute: ([vin,vz,iz,il]) => vin <= vz ? fail('Supply voltage must exceed the zener voltage.') : pass([
    reading('Series resistor', (vin-vz)/(iz+il), 'ohm'),
    reading('Resistor dissipation', (vin-vz)*(iz+il), 'W'),
    reading('Zener dissipation', vz*iz, 'W')
  ])},
  {id:'bjt', category:'Semiconductors', title:'BJT Base Resistor', help:'Ib = Ic / selected forced gain; Rb = (Vdrive − Vbe)/Ib.', fields:[
    {label:'Drive voltage', initial:'3.3', unit:'V'}, {label:'Base-emitter voltage', initial:'0.7', unit:'V'},
    {label:'Collector current', initial:'100', unit:'A', unitIndex:1}, {label:'Selected gain', initial:'10', unit:'num'}
  ], compute: ([vd,vbe,ic,gain]) => vd <= vbe ? fail('Drive voltage must exceed the base-emitter voltage.') : pass([
    reading('Base current', ic/gain, 'A'), reading('Base resistor', (vd-vbe)/(ic/gain), 'ohm')
  ])},
  {id:'mosgate', category:'Semiconductors', title:'MOSFET Gate Drive', help:'Average gate current = Qg × f, driver energy per cycle = Qg × Vg.', fields:[
    {label:'Gate charge', initial:'20', unit:'C', unitIndex:3},
    {label:'Switching frequency', initial:'100', unit:'Hz', unitIndex:1},
    {label:'Gate drive voltage', initial:'10', unit:'V'}
  ], compute: ([q,f,v]) => pass([
    reading('Average gate current', q*f, 'A'), reading('Gate-drive energy', q*v, 'J'), reading('Average gate-drive power', q*f*v, 'W')
  ])},
  {id:'bridge', category:'Semiconductors', title:'Bridge Rectifier Peak', help:'Approximate unloaded reservoir peak: √2 × Vrms − 2Vf.', fields:[
    {label:'AC RMS voltage', initial:'12', unit:'V'}, {label:'Drop per diode', initial:'0.7', unit:'V', allowZero:true}
  ], compute: ([v,vf]) => v*Math.SQRT2 < 2*vf ? fail('Input peak is below the two diode drops.') : pass([
    reading('Approximate peak output', v*Math.SQRT2 - 2*vf, 'V', true)
  ])},
  {id:'regulator', category:'Semiconductors', title:'Linear Regulator Dissipation', help:'Pheat = (Vin − Vout) × Iout + Vin × Iq.', fields:[
    {label:'Input voltage', initial:'12', unit:'V'}, {label:'Output voltage', initial:'5', unit:'V'},
    {label:'Output current', initial:'100', unit:'A', unitIndex:1}, {label:'Quiescent current', initial:'0', unit:'A', unitIndex:1, allowZero:true}
  ], compute: ([vin,vout,i,iq]) => vin < vout ? fail('Input voltage must be at least the output voltage.') : pass([
    reading('Heat dissipation', (vin-vout)*i + vin*iq, 'W', vin===vout && iq===0),
    reading('Output power', vout*i, 'W')
  ])},
  {id:'pack', category:'Batteries and charging', title:'Battery Pack Configuration', help:'Identical cells only: series count increases voltage; parallel count increases capacity.', fields:[
    {label:'Cell voltage', initial:'3.7', unit:'V'}, {label:'Cell capacity', initial:'3000', unit:'Ah', unitIndex:1},
    {label:'Cells in series', initial:'2', unit:'num'}, {label:'Parallel groups', initial:'2', unit:'num'}
  ], compute: ([v,c,s,p]) => (!integer(s) || !integer(p)) ? fail('Cell counts must be whole numbers.') : pass([
    reading('Pack voltage', v*s, 'V'), reading('Pack capacity', c*p, 'Ah'), reading('Nominal pack energy', v*s*c*p, 'Wh')
  ])},
  {id:'charge', category:'Batteries and charging', title:'Battery Charge Time', help:'Ideal estimate: time = required capacity / (charge current × efficiency).', fields:[
    {label:'Capacity to replenish', initial:'2000', unit:'Ah', unitIndex:1},
    {label:'Charge current', initial:'500', unit:'A', unitIndex:1},
    {label:'Assumed efficiency', initial:'80', unit:'pct'}
  ], compute: ([c,i,e]) => e > 100 ? fail('Efficiency must be from 0 to 100%.') : pass([
    reading('Estimated charge time', c/(i*(e/100)), 'h')
  ])},
  {id:'percent', category:'Batteries and charging', title:'Battery Capacity Percentage', help:'Remaining capacity percentage = 100 × measured remaining capacity / reference full capacity.', fields:[
    {label:'Remaining capacity', initial:'1500', unit:'Ah', unitIndex:1, allowZero:true},
    {label:'Full reference capacity', initial:'3000', unit:'Ah', unitIndex:1}
  ], compute: ([a,b]) => a > b ? fail('Remaining capacity cannot exceed reference capacity.') : pass([
    reading('Capacity percentage', 100*(a/b), 'pct', a===0)
  ])},
  {id:'trace', category:'PCB engineering', title:'PCB Trace Resistance', help:'R = ρL/(width × thickness), plus voltage drop and I²R.', fields:[
    {label:'Resistivity', initial:'17.2', unit:'rho', unitIndex:1},
    {label:'Trace length', initial:'100', unit:'m', unitIndex:2},
    {label:'Trace width', initial:'1', unit:'m', unitIndex:2},
    {label:'Copper thickness', initial:'35', unit:'m', unitIndex:3},
    {label:'Current', initial:'1', unit:'A', allowZero:true}
  ], compute: ([rho,l,w,t,i]) => {
    const r = rho*l/(w*t);
    return pass([reading('Trace resistance', r, 'ohm'), reading('Voltage drop', r*i, 'V', i===0), reading('Trace power loss', r*i*i, 'W', i===0)]);
  }},
  {id:'width', category:'PCB engineering', title:'Trace Width by Current Density', help:'Width = current/(specified current density × thickness).', fields:[
    {label:'Current', initial:'1', unit:'A'}, {label:'Selected current density', initial:'10', unit:'dens', unitIndex:1},
    {label:'Copper thickness', initial:'35', unit:'m', unitIndex:3}
  ], compute: ([i,j,t]) => pass([reading('Required width', i/(j*t), 'm')])},
  {id:'loaded', category:'Resistor engineering', title:'Loaded Voltage Divider', help:'Rbottom = R2 || load. Vout = Vin × Rbottom/(R1 + Rbottom).', fields:[
    {label:'Input voltage', initial:'12', unit:'V'}, {label:'R1', initial:'1000', unit:'ohm'},
    {label:'R2', initial:'2000', unit:'ohm'}, {label:'Load resistance', initial:'2000', unit:'ohm'}
  ], compute: ([vin,r1,r2,rl]) => {
    const lower = Math.min(r2,rl)/(1+Math.min(r2,rl)/Math.max(r2,rl));
    const output = lower >= r1 ? vin/(1+r1/lower) : (vin*(lower/r1))/(1+lower/r1);
    return pass([reading('Effective lower resistance', lower, 'ohm'), reading('Loaded voltage', output, 'V'), reading('Load current', output/rl, 'A')]);
  }},
  {id:'gain', category:'Semiconductors', title:'Measured BJT DC Gain', help:'DC current gain = Ic/Ib. Emitter current = Ic + Ib.', fields:[
    {label:'Collector current', initial:'100', unit:'A', unitIndex:1}, {label:'Base current', initial:'2', unit:'A', unitIndex:1}
  ], compute: ([ic,ib]) => pass([reading('Measured DC gain', ic/ib, 'num'), reading('Emitter current', ic+ib, 'A')])},
  {id:'shockley', category:'Semiconductors', title:'Shockley Diode Model', help:'Forward current = Is × expm1(Vf/(n × kT/q)).', fields:[
    {label:'Forward voltage', initial:'0.6', unit:'V', allowZero:true},
    {label:'Saturation current', initial:'1e-12', unit:'A'},
    {label:'Ideality factor', initial:'2', unit:'num'},
    {label:'Junction temperature (K)', initial:'300', unit:'num'}
  ], compute: ([vf,is,n,t]) => {
    const k=1.380649e-23, q=1.602176634e-19, vt=(k/q)*t;
    if (n < 1 || !finite(vt) || vt <= 0) return fail('Use an ideality factor of at least 1 and a positive temperature.');
    const exponent = (vf/n)/vt;
    const current = vf===0 ? 0 : (exponent < 700 ? is*Math.expm1(exponent) : Math.exp(Math.log(is)+exponent));
    return pass([reading('Thermal voltage', vt, 'V'), reading('Model forward current', current, 'A', vf===0), reading('Device power', vf*current, 'W', vf===0)]);
  }},
  {id:'mosloss', category:'Semiconductors', title:'MOSFET Conduction and Switching Loss', help:'Conduction = Irms² × Rds(on). Overlap loss ≈ Vds × Iswitch × (tr+tf) × f/2.', fields:[
    {label:'RDS(on)', initial:'10', unit:'ohm', unitIndex:3}, {label:'RMS device current', initial:'5', unit:'A'},
    {label:'Switching drain voltage', initial:'48', unit:'V'}, {label:'Transition current', initial:'5', unit:'A'},
    {label:'Total rise + fall time', initial:'100', unit:'s', unitIndex:3, allowZero:true},
    {label:'Switching frequency', initial:'100', unit:'Hz', unitIndex:1}
  ], compute: ([rds,irms,v,i,t,f]) => {
    if (t*f > 1) return fail('Combined transition duration exceeds one switching period.');
    const conduction = irms*irms*rds, switching = .5*v*i*t*f;
    return pass([reading('Conduction loss', conduction, 'W'), reading('Estimated switching loss', switching, 'W', t===0), reading('Combined loss', conduction+switching, 'W')]);
  }},
  {id:'ripple', category:'Semiconductors', title:'Rectifier Ripple and Reservoir', help:'Approximate ripple = I/(fpulse × C).', fields:[
    {label:'Line frequency', initial:'50', unit:'Hz'},
    {label:'Rectification', initial:'1', choices:['Half-wave','Full-wave']},
    {label:'DC load current', initial:'500', unit:'A', unitIndex:1},
    {label:'Installed capacitance', initial:'2200', unit:'F', unitIndex:2},
    {label:'Target ripple voltage', initial:'0.5', unit:'V'}
  ], compute: ([f,mode,i,c,vr]) => {
    const pulses = mode===0 ? f : 2*f;
    return pass([
      reading('Ripple frequency', pulses, 'Hz'),
      reading('Approximate ripple (peak-to-peak)', (i/pulses)/c, 'V'),
      reading('Required reservoir capacitance', (i/pulses)/vr, 'F')
    ]);
  }},
  {id:'calibrate', category:'Batteries and charging', title:'Battery Calibration Interpolation', help:'Interpolates between two user-supplied voltage/capacity calibration points.', fields:[
    {label:'Measured voltage', initial:'3.7', unit:'V'}, {label:'Low calibration voltage', initial:'3.5', unit:'V'},
    {label:'Low capacity (%)', initial:'20', unit:'pct', allowZero:true}, {label:'High calibration voltage', initial:'3.9', unit:'V'},
    {label:'High capacity (%)', initial:'80', unit:'pct'}
  ], compute: ([v,vl,cl,vh,ch]) => {
    if (vh <= vl || ch <= cl || ch > 100 || v < vl || v > vh) return fail('Use ascending calibration points from 0 to 100% and a voltage within them.');
    const pct = cl + (ch-cl)*((v-vl)/(vh-vl));
    return pass([reading('Interpolated capacity', pct, 'pct', pct===0)]);
  }},
  {id:'thermal', category:'PCB engineering', title:'PCB Thermal Trace Estimate', help:'Legacy IPC-2221 estimate. Limit: 40 A, 100 °C rise. Validate cooling independently.', fields:[
    {label:'Design current', initial:'2', unit:'A'}, {label:'Allowed rise (°C)', initial:'10', unit:'num'},
    {label:'Copper thickness', initial:'35', unit:'m', unitIndex:3}, {label:'Existing trace width', initial:'1', unit:'m', unitIndex:2},
    {label:'PCB layer', initial:'0', choices:['External','Internal']}
  ], compute: ([i,dt,th,w,layer]) => {
    if (i > 40 || dt > 100) return fail('Legacy model is limited to 40 A and 100 °C rise.');
    const mil = 25.4e-6, k = layer===0 ? .048 : .024, coefficient = k * dt ** .44;
    const required = ((i/coefficient) ** (1/.725)) * mil * mil / th;
    const predicted = coefficient * ((th/mil)*(w/mil)) ** .725;
    if (predicted > 40) return fail('Predicted current exceeds the legacy model range of 40 A.');
    return pass([reading('Estimated required width', required, 'm'), reading('Estimated current at existing width', predicted, 'A')]);
  }},
  {id:'sag', category:'Batteries and charging', title:'Battery Load Test', help:'R = (Vopen − Vload) / I. Includes contact and lead resistance.', fields:[
    {label:'Open voltage', initial:'4.1', unit:'V'}, {label:'Loaded voltage', initial:'3.9', unit:'V'}, {label:'Load current', initial:'2', unit:'A'}
  ], compute: ([a,b,c]) => b > a ? fail('Loaded voltage exceeds the open-circuit voltage.') : pass([
    reading('Voltage sag', a-b, 'V', true), reading('Effective resistance', (a-b)/c, 'ohm', true), reading('Internal loss', (a-b)*c, 'W', true)
  ])},
  {id:'shunt', category:'PCB engineering', title:'Current Sense Shunt', help:'R = Vsense / Imax. P = Imax × Vsense.', fields:[
    {label:'Full-scale current', initial:'5', unit:'A'}, {label:'Sense voltage', initial:'0.05', unit:'V'}, {label:'Amplifier gain', initial:'20', unit:'num'}
  ], compute: ([i,v,g]) => pass([reading('Shunt resistance', v/i, 'ohm'), reading('Full-scale dissipation', i*v, 'W'), reading('Amplifier output', v*g, 'V')])},
  {id:'leak', category:'PCB engineering', title:'DC Rail Leakage', help:'I = V / R. P = V × I. Steady resistive load only.', fields:[
    {label:'Rail voltage', initial:'1.8', unit:'V'}, {label:'Resistance to ground', initial:'900', unit:'ohm'}
  ], compute: ([v,r]) => pass([reading('Leakage current', v/r, 'A'), reading('Power loss', v*(v/r), 'W')])},
  {id:'cable', category:'PCB engineering', title:'USB Cable Load Test', help:'Rloop = (Vsource − Vdevice) / I. Measure both ends at the same steady load.', fields:[
    {label:'Source voltage', initial:'5', unit:'V'}, {label:'Device voltage', initial:'4.8', unit:'V'}, {label:'Load current', initial:'2', unit:'A'}
  ], compute: ([a,b,c]) => b > a ? fail('Device voltage exceeds the source voltage. Check the measurement points.') : pass([
    reading('Loop resistance', (a-b)/c, 'ohm', true), reading('Cable loss', (a-b)*c, 'W', true), reading('Delivered power', b*c, 'W')
  ])}
];

export function calculate(id, values) {
  const calc = calculators.find(item => item.id === id);
  if (!calc) return fail('Unknown calculator.');
  if (calc.computeText) return calc.computeText(values);
  return calc.compute(values);
}

function paintIndex(choiceList, value) {
  const name = choiceList[value];
  const index = COLORS.indexOf(name.replace(/ \(.*\)$/, ''));
  return index < 0 ? 0 : index;
}

function bandSvg(calc, indexes) {
  const colors = calc.fields.map((field, i) => PAINT[paintIndex(field.choices, indexes[i])] );
  const xs = calc.preview === 3 ? [90,140,190] : calc.preview === 4 ? [78,126,174,273] : calc.preview === 5 ? [70,112,154,210,300] : [62,100,138,186,250,330];
  return `<svg class="band-preview" id="resistor" viewBox="0 0 420 78" aria-label="Resistor preview"><path stroke="#999" stroke-width="6" d="M0 39H420"/><rect x="42" y="10" width="336" height="58" rx="22" fill="#ead5a9" stroke="#595149" stroke-width="2"/>${colors.map((c,i)=>`<rect x="${xs[i]}" y="11" width="18" height="56" fill="${c}"/>`).join('')}</svg>`;
}

export function initElectronics(root) {
  const historyKey = 'phoneway-electronics-history';
  let current = calculators[0];
  let category = 'All';
  const loadHistory = () => { try { return JSON.parse(localStorage.getItem(historyKey) || '[]'); } catch { return []; } };
  const saveHistory = items => { try { localStorage.setItem(historyKey, JSON.stringify(items.slice(0,30))); } catch {} };

  root.innerHTML = `<div class="layout"><aside class="side"><label class="search" style="width:100%"><input id="calc-search" type="search" placeholder="Search calculators" aria-label="Search calculators"></label><div class="cats" id="calc-cats"></div><div id="calc-list"></div></aside><div><div id="calc"></div><div class="toolbar" style="margin-top:14px"><button id="copy-result">Copy result</button><button id="reset-calc">Reset</button><button id="save-history">Save to history</button></div><div class="history"><h2 style="font-size:18px">History</h2><ol id="calc-history"></ol></div></div></div>`;

  const cats = ['All', ...new Set(calculators.map(c => c.category))];
  const renderCats = () => {
    root.querySelector('#calc-cats').innerHTML = cats.map(name => `<button data-cat="${name}" aria-pressed="${name===category}">${name}</button>`).join('');
  };
  const visible = () => {
    const q = root.querySelector('#calc-search').value.trim().toLowerCase();
    return calculators.filter(c => (category==='All' || c.category===category) && (!q || `${c.title} ${c.help} ${c.category}`.toLowerCase().includes(q)));
  };
  const renderList = () => {
    root.querySelector('#calc-list').innerHTML = visible().map(c => `<button data-id="${c.id}" aria-pressed="${c.id===current.id}">${c.title}</button>`).join('') || '<p class="note">No matching calculators.</p>';
  };
  const renderHistory = () => {
    const items = loadHistory();
    root.querySelector('#calc-history').innerHTML = items.length ? items.map(item => `<li>${item}</li>`).join('') : '<li class="note">No saved calculations yet.</li>';
  };

  function select(id) {
    current = calculators.find(c => c.id === id) || calculators[0];
    const box = root.querySelector('#calc');
    box.innerHTML = `<h2 style="font-size:26px">${current.title}</h2><p>${current.help}</p><div class="fields"></div>${current.preview ? '<div id="preview-slot"></div>' : ''}<output id="out" aria-live="polite"></output>`;
    const inputs = current.fields.map(field => {
      const label = document.createElement('label');
      label.textContent = field.label;
      if (field.choices) {
        const select = document.createElement('select');
        field.choices.forEach((name, i) => select.add(new Option(name, i)));
        select.value = field.initial;
        label.append(select); box.querySelector('.fields').append(label); return {field, input:select};
      }
      if (field.text) {
        const input = document.createElement('input');
        input.value = field.initial; input.spellcheck = false;
        label.append(input); box.querySelector('.fields').append(label); return {field, input};
      }
      const wrap = document.createElement('div'); wrap.className = 'unitrow';
      const input = document.createElement('input');
      input.type = 'text'; input.inputMode = 'decimal'; input.placeholder = field.optional ? 'blank' : '';
      input.value = field.initial;
      wrap.append(input);
      let unit = null;
      if (field.unit && UNITS[field.unit].length > 1) {
        unit = document.createElement('select');
        UNITS[field.unit].forEach((item, i) => unit.add(new Option(item[0], i)));
        unit.value = String(field.unitIndex || 0);
        wrap.append(unit);
      }
      label.append(wrap); box.querySelector('.fields').append(label);
      return {field, input, unit};
    });

    const update = () => {
      try {
        let result;
        if (current.computeText) result = current.computeText(inputs[0].input.value);
        else {
          const values = inputs.map(({field, input, unit}) => {
            if (field.choices) return Number(input.value);
            const factor = unit ? UNITS[field.unit][Number(unit.value)][1] : (field.unit ? UNITS[field.unit][field.unitIndex||0][1] : 1);
            if (input.value.trim() === '' && field.optional) return null;
            return parseInput(input.value, factor, !!field.allowZero);
          });
          if (!current.fields.some(f => f.optional) && values.some(v => v == null && typeof v !== 'number'))
            result = fail('Enter valid values in every field.');
          else result = current.compute(values);
          if (current.preview) root.querySelector('#preview-slot').innerHTML = bandSvg(current, inputs.map(i => Number(i.input.value)));
        }
        const out = root.querySelector('#out');
        out.textContent = result.error || result.readings.map(item => `${item.label}: ${formatReading(item)}`).join('  ·  ');
        out.dataset.copy = out.textContent;
      } catch (err) {
        root.querySelector('#out').textContent = err.message || 'Enter valid values.';
      }
    };
    inputs.forEach(({input, unit}) => { input.oninput = update; if (unit) unit.onchange = update; });
    update();
    renderList();
  }

  root.querySelector('#calc-cats').onclick = e => {
    const btn = e.target.closest('button'); if (!btn) return;
    category = btn.dataset.cat; renderCats(); renderList();
  };
  root.querySelector('#calc-list').onclick = e => {
    const btn = e.target.closest('button'); if (btn?.dataset.id) select(btn.dataset.id);
  };
  root.querySelector('#calc-search').oninput = renderList;
  root.querySelector('#copy-result').onclick = async () => {
    const text = root.querySelector('#out')?.dataset.copy || root.querySelector('#out')?.textContent || '';
    try { await navigator.clipboard.writeText(text); root.querySelector('#copy-result').textContent = 'Copied'; setTimeout(()=>root.querySelector('#copy-result').textContent='Copy result', 1200); }
    catch { root.querySelector('#out').textContent = text; }
  };
  root.querySelector('#reset-calc').onclick = () => select(current.id);
  root.querySelector('#save-history').onclick = () => {
    const text = `${current.title}: ${root.querySelector('#out').textContent}`;
    const items = loadHistory(); items.unshift(text); saveHistory(items); renderHistory();
  };
  renderCats(); renderHistory(); select(current.id);
}
