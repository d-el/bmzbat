// Structures of the data are described in net/src/webData.cpp, change them together

/******************************************************************************
 * Reader of the packed little-endian structures
 */
class Reader{
	constructor(buffer){ this.view = new DataView(buffer); this.pos = 0; }
	u8(){ return this.view.getUint8(this.pos++); }
	i8(){ return this.view.getInt8(this.pos++); }
	u16(){ this.pos += 2; return this.view.getUint16(this.pos - 2, true); }
	i16(){ this.pos += 2; return this.view.getInt16(this.pos - 2, true); }
	u32(){ this.pos += 4; return this.view.getUint32(this.pos - 4, true); }
	i32(){ this.pos += 4; return this.view.getInt32(this.pos - 4, true); }
	array(number, type){ return Array.from({length: number}, () => this[type]()); }
	string(size){
		const s = this.array(size, 'u8');
		const end = s.indexOf(0);
		return String.fromCharCode(...(end < 0 ? s : s.slice(0, end)));
	}
}

function checkSize(actual, expected){
	if(actual != expected) throw new Error('Data format is changed, reload the page');
}

/******************************************************************************
 * Names
 */
const PROTECTIONS = {
	1: 'OVP_L1', 2: 'OVP_L2', 3: 'OVP_CRIT', 4: 'UVP_L1', 5: 'UVP_L2', 6: 'UVP_DEEP', 7: 'PACK_OVP', 8: 'PACK_UVP',
	9: 'CHG_OTP_CRIT', 10: 'DSG_OTP_CRIT', 11: 'CHG_OTP_L1', 12: 'DSG_OTP_L1', 13: 'CHG_OTP_L2', 14: 'DSG_OTP_L2',
	15: 'CHG_UTP_L1', 16: 'DSG_UTP_L1', 17: 'CHG_UTP_L2', 18: 'DSG_UTP_L2', 19: 'DOC_L1', 20: 'COC_L1', 21: 'DOC_L2', 22: 'COC_L2',
	23: 'DSC_SHORT', 24: 'CHG_SHORT', 26: 'CELL_IMBAL', 27: 'TEMP_DELTA_L1', 28: 'TEMP_DELTA_L2', 31: 'HVIL/EXT_DIS'
};
const FETS = ['DSG_FET', 'CHG_FET', 'AUX_PRECHG', 'BAL_ACTIVE', 'CONT_CH0', 'FAULT_LATCH', 'PRECHG_OK', 'CONT_CH1'];
const MODES = ['BAL_ON', 'STANDBY', 'SHUTDOWN', 'PRECHG_FET', 'CHG_SENS_ERR'];
const INV_STATES = ['Standby', 'Selfcheck', 'Normal', 'Alarm', 'Fault', 'Activating'];
const INV_TYPES = {
	0x0002: 'String', 0x0003: '1ph hybrid', 0x0004: 'Micro', 0x0005: '3ph LV hybrid', 0x0006: '3ph HV hybrid', 0x0500: '3ph LV hybrid'
};
const INV_WARNINGS = {2: 'Fan', 3: 'Grid phase', 4: 'Meter comm', 31: 'Battery loss', 32: 'Parallel comm'};
const INV_FAULTS = {
	7: 'DC/DC soft start', 10: 'Aux power', 13: 'Mode changed', 18: 'AC overcurrent', 20: 'DC overcurrent', 23: 'AC leakage',
	24: 'DC insulation', 26: 'DC bus unbalance', 29: 'Parallel cable', 35: 'No AC grid', 42: 'AC low voltage', 47: 'AC frequency',
	56: 'DC bus low', 63: 'ARC fault', 64: 'Overheat'
};

/******************************************************************************
 * Formatting
 */
const fix = (value, power, unit) => (value / 10 ** power).toFixed(power) + (unit ? ' ' + unit : '');
const hex = (value, digits) => '0x' + value.toString(16).toUpperCase().padStart(digits, '0');
const date = (value) => value ? new Date(value * 1000).toISOString().slice(0, 10).split('-').reverse().join('.') : '--';
const flags = (value, names) => names.filter((name, bit) => value >> bit & 1).join(', ');
const hexFlags = (value, digits, names) => hex(value, digits) + (value ? ' ' + flags(value, names) : '');

function uptime(s){
	const two = (v) => String(Math.floor(v)).padStart(2, '0');
	return Math.floor(s / 86400) + 'd ' + two(s / 3600 % 24) + ':' + two(s / 60 % 60) + ':' + two(s % 60);
}

function invBits(regs, prefix, names){
	const list = [];
	regs.forEach((reg, i) => {
		for(let bit = 0; bit < 16; bit++){
			const code = i * 16 + bit + 1;
			if(reg >> bit & 1) list.push((prefix + String(code).padStart(2, '0') + ' ' + (names[code] || '')).trim());
		}
	});
	return list;
}

/******************************************************************************
 * Page. Elements are created once, then only their text is changed
 */
function element(parent, key, tag, className){
	let el = [...parent.children].find((child) => child.dataset.key == key);
	if(!el){
		el = document.createElement(tag);
		el.dataset.key = key;
		if(className) el.className = className;
		parent.appendChild(el);
	}
	return el;
}

function setText(el, text){
	if(el.textContent !== String(text)) el.textContent = text;
}

function header(parent, text, alarm){
	const el = element(parent, 'header', 'h1');
	setText(el, text);
	el.classList.toggle('alarm', !!alarm);
	return element(parent, 'cards', 'div', 'cards');
}

// Name of the opened tab is in the address, so it is kept after reload of the page
function currentTab(){
	return location.hash == '#inverter' ? 'inverter' : 'batteries';
}

function showTab(){
	const tab = currentTab();
	document.querySelectorAll('[data-tab]').forEach((el) => { el.hidden = el.dataset.tab != tab; });
	document.querySelectorAll('nav a').forEach((el) => el.classList.toggle('active', el.hash == '#' + tab));
	scrollTo(0, 0);
}

// rows: [name, value, is alarm]
function table(parent, title, rows){
	const card = element(parent, title, 'div', 'card');
	setText(element(card, 'title', 'h2'), title);
	const body = element(element(card, 'table', 'table'), 'body', 'tbody');
	while(body.children.length > rows.length) body.lastChild.remove();
	rows.forEach(([name, value, alarm], i) => {
		const row = element(body, i, 'tr');
		setText(element(row, 'name', 'td'), name);
		const cell = element(row, 'value', 'td');
		setText(cell, value);
		cell.classList.toggle('alarm', !!alarm);
	});
}

/******************************************************************************
 * Batteries
 */
function batteryState(bat){ // The same as Battery::get_ready_string()
	return bat.alarm ? 'alarm' : bat.mode & 4 ? 'off' : bat.mode & 2 ? 'ready' : bat.mode & 1 ? 'nc' : 'busy';
}

function readBatteries(buffer){
	const r = new Reader(buffer);
	const recordSize = r.u8();
	const number = r.u8();
	const data = {
		version: r.array(3, 'u8').join('.'), uptime: r.u32(), heapFree: r.u32(), heapMin: r.u32(),
		soc: r.u8(), tmax: r.i8(), voltage: r.u32(), current: r.i32(), capacity: r.u32(), bat: []
	};
	checkSize(buffer.byteLength, r.pos + number * recordSize);
	for(let i = 0; i < number; i++){
		const start = r.pos;
		data.bat.push({
			id: r.u8(), alarm: r.u8(), mode: r.u8(), soc: r.u8(), soh: r.u8(), mainSwitch: r.u8(), cellMin: r.u8(), cellMax: r.u8(),
			voltage: r.u16(), current: r.i16(), rated: r.u16(), vdelta: r.u16(), vmin: r.u16(), vmax: r.u16(),
			tmax: r.i8(), temperatures: r.array(6, 'i8'), shunt: r.u8(), cells: r.array(16, 'u16'), balance: r.u16(),
			protections: r.u32(), afe: r.u16(), crit: r.u8(), fet: r.u8(), c0x: r.u16(), minMax: r.u16(), sys: r.u8(), aux: r.array(2, 'u8')
		});
		checkSize(r.pos - start, recordSize);
	}
	return data;
}

function showCells(cards, bat){
	const card = element(cards, 'Cells, mV', 'div', 'card');
	setText(element(card, 'title', 'h2'), 'Cells, mV');
	const grid = element(card, 'grid', 'div', 'cells');
	bat.cells.forEach((cell, i) => {
		const el = element(grid, i, 'div');
		setText(element(el, 'name', 'small'), 'C' + String(i + 1).padStart(2, '0'));
		setText(element(el, 'value', 'span'), cell >> 14 & 1 ? '----' : cell & 0x3FFF);
		el.classList.toggle('balance', !!(bat.balance >> i & 1));
		el.classList.toggle('min', i == bat.cellMin);
		el.classList.toggle('max', i == bat.cellMax);
	});
	setText(element(card, 'legend', 'p'), '▼ min   ▲ max   red - balancing');
}

function showBatteries(data){
	const alarms = data.bat.filter((bat) => bat.alarm).map((bat) => bat.id);
	const cards = header(document.querySelector('#summary'), 'BMZbat', false);
	document.querySelector('nav a[href="#batteries"]').classList.toggle('alarm', alarms.length > 0);
	table(cards, 'All batteries', [
		['Online', data.bat.length],
		['Alarm', alarms.length ? 'battery ' + alarms.join(', ') : 'none', alarms.length],
		['Voltage', fix(data.voltage, 3, 'V')],
		['Current', fix(data.current, 2, 'A')],
		['Power', (data.voltage * data.current / 1e5).toFixed(0) + ' W'],
		['SOC', data.soc + ' %'],
		['Remaining energy', data.capacity + ' Wh'],
		['Max temperature', data.tmax + ' °C']
	]);
	table(cards, 'Panel', [
		['Firmware', data.version],
		['Uptime', uptime(data.uptime)],
		['Free heap', data.heapFree + ' B'],
		['Min free heap', data.heapMin + ' B']
	]);

	const list = document.querySelector('#batteries');
	[...list.children].forEach((el) => {
		if(!data.bat.some((bat) => bat.id == el.dataset.key)) el.remove(); // Went offline
	});
	data.bat.forEach((bat) => {
		const cards = header(element(list, bat.id, 'section'), 'Battery ' + bat.id + ' - ' + batteryState(bat), bat.alarm);
		const errors = Object.keys(PROTECTIONS).filter((bit) => bat.protections >>> bit & 1).map((bit) => PROTECTIONS[bit]);
		table(cards, 'Measurements', [
			['Voltage', fix(bat.voltage, 3, 'V')],
			['Current', fix(bat.current, 2, 'A')],
			['Rated current', fix(bat.rated, 1, 'A')],
			['SOC', bat.soc + ' %'],
			['SOH', bat.soh + ' %'],
			['Cell min C' + String(bat.cellMin + 1).padStart(2, '0'), bat.vmin + ' mV'],
			['Cell max C' + String(bat.cellMax + 1).padStart(2, '0'), bat.vmax + ' mV'],
			['Delta', bat.vdelta + ' mV'],
			['Max temperature', bat.tmax + ' °C'],
			['T1 - T3', bat.temperatures.slice(0, 3).join(' / ') + ' °C'],
			['T4 - T6', bat.temperatures.slice(3).join(' / ') + ' °C']
		]);
		showCells(cards, bat);
		table(cards, 'Status', [
			['Errors', errors.join(', ') || 'none', errors.length],
			['Protections', hex(bat.protections, 8), errors.length],
			['AFE', hex(bat.afe, 4), bat.afe],
			['AFE critical', hex(bat.crit, 2), bat.crit],
			['Current sensor', bat.shunt ? 'error' : 'ok', bat.shunt],
			['System error', hex(bat.sys, 2), bat.sys],
			['Main switch', bat.mainSwitch],
			['FET', hexFlags(bat.fet, 2, FETS)],
			['Mode', hexFlags(bat.mode, 2, MODES)],
			['Balance', hex(bat.balance, 4)],
			['Cells min/max', hex(bat.minMax, 4)],
			['Status c0x', hex(bat.c0x, 4)],
			['Aux status', bat.aux.map((v) => hex(v, 2)).join(' ')]
		]);
	});
}

function readInfo(buffer){
	const r = new Reader(buffer);
	const recordSize = r.u8();
	const number = r.u8();
	checkSize(buffer.byteLength, r.pos + number * recordSize);
	const list = [];
	for(let i = 0; i < number; i++){
		const start = r.pos;
		list.push({
			id: r.u8(), done: r.u8(), blocks: [r.string(33), r.string(33), r.string(33), r.string(33)],
			valid: r.u32(), values: r.array(23, 'i32')
		});
		checkSize(r.pos - start, recordSize);
	}
	return list;
}

function showInfo(list){
	list.forEach((info) => {
		const section = [...document.querySelector('#batteries').children].find((el) => el.dataset.key == info.id);
		if(!section) return;
		const cards = element(section, 'cards', 'div', 'cards');
		const val = (i, format) => info.valid >> i & 1 ? format(info.values[i]) : info.done ? '--' : 'reading...';
		const raw = (i) => val(i, String);
		const mV = (i) => val(i, (v) => v + ' mV');
		const deg = (i) => val(i, (v) => v + ' °C');
		table(cards, 'Identifiers', [
			['Vendor', info.blocks[0]],
			['Model', info.blocks[1]],
			['Batch', info.blocks[2]],
			['Serial number', info.blocks[3]],
			['Firmware', val(0, (v) => fix(v, 2))],
			['Manufactured', val(1, (v) => date(v >>> 0))],
			['Lot', val(2, (v) => v >>> 0)],
			['Flashed', val(3, (v) => date(v >>> 0))],
			['Node ID', raw(21)],
			['Config version', raw(22)]
		]);
		table(cards, 'Limits', [
			['OVP L1', mV(4)],
			['OVP L1 recovery', mV(5)],
			['OVP L2', mV(6)],
			['OVP max', mV(7)],
			['UVP warning', mV(8)],
			['UVP work min', mV(9)],
			['UVP cutoff', mV(10)],
			['UVP deep', mV(11)],
			['Current limit 1', raw(19)],
			['Current limit 2', raw(20)]
		]);
		table(cards, 'Temperature & balance', [
			['OTP L1', deg(15)],
			['OTP L2', deg(16)],
			['UTP L1', deg(17)],
			['UTP L2', deg(18)],
			['Balance start', mV(12)],
			['Balance delta', mV(13)],
			['Balance cell min', mV(14)]
		]);
	});
}

/******************************************************************************
 * Inverter
 */
function readInverter(buffer){
	const r = new Reader(buffer);
	checkSize(buffer.byteLength, r.u8());
	const connected = r.u8();
	const valid = r.u8();
	const state = {
		status: r.i16(), tempDc: r.i16(), tempAc: r.i16(), voltage: r.u16(), load: r.u16(), rated: r.u16(),
		batVoltage: r.u16(), batCurrent: r.i16(), chargeVoltage: r.u16(), chargeCurrent: r.i16(), capacity: r.u16()
	};
	// Registers, the unnecessary ones are skipped
	const skip = (number) => { r.pos += number * 2; };
	const power = {}, src = {}, day = {}, id = {};
	power.grid = r.i16(); skip(5); power.inverter = r.i16(); skip(2); power.load = r.i16();
	src.soc = r.u16(); skip(1); src.pv1 = r.u16(); src.pv2 = r.u16(); skip(2); src.battery = r.i16(); skip(3); src.grid = r.u16();
	const bms = {
		dischargeVoltage: r.u16(), chargeCurrent: r.u16(), dischargeCurrent: r.u16(), soc: r.u16(), voltage: r.u16(), current: r.i16()
	};
	skip(1); bms.maxCharge = r.u16(); bms.maxDischarge = r.u16(); bms.alarm = r.u16(); bms.fault = r.u16(); skip(1); bms.protocol = r.u16();
	const faults = {warnings: r.array(2, 'u16'), faults: r.array(4, 'u16')};
	day.charge = r.u16(); day.discharge = r.u16(); skip(4); day.gridImport = r.u16(); day.gridExport = r.u16(); skip(1);
	day.gridFrequency = r.u16(); skip(4); day.load = r.u16();
	const pvDay = r.u16();
	const gridVoltage = r.u16();
	id.type = r.u16(); id.address = r.u16(); id.protocol = r.u16();
	id.sn = r.array(5, 'u16').map((v) => String.fromCharCode(v >> 8, v & 0xFF)).join('');
	skip(2); id.commLo = r.u16(); id.main = r.array(3, 'u16'); id.commHi = r.u16(); skip(3); id.mpptPhases = r.u16();
	checkSize(r.pos, buffer.byteLength);

	const block = (bit, data) => valid >> bit & 1 ? data : null;
	return {
		connected, state, power: block(0, power), src: block(1, src), bms: block(2, bms), faults: block(3, faults),
		day: block(4, day), pvDay: block(5, pvDay), gridVoltage: block(6, gridVoltage), id: block(7, id)
	};
}

function showInverter(inv){
	const section = document.querySelector('#inverter');
	const s = inv.state;
	const cards = header(section, 'Inverter - ' + (inv.connected ? INV_STATES[s.status] || 'state ' + s.status : 'no connection'),
			!inv.connected || s.status == 3 || s.status == 4);
	if(!inv.connected){
		cards.replaceChildren();
		return;
	}
	const val = (data, format) => data === null ? 'reading...' : format(data);
	const word = (v) => hex(v, 4).slice(2);

	table(cards, 'State', [
		['Voltage', fix(s.voltage, 1, 'V')],
		['Load', s.load + ' W'],
		['Rated power', fix(s.rated, 1, 'W')],
		['DC temperature', fix(s.tempDc, 1, '°C')],
		['AC temperature', fix(s.tempAc, 1, '°C')],
		['Battery voltage', fix(s.batVoltage, 2, 'V')],
		['Battery current', fix(s.batCurrent, 2, 'A')],
		['Battery capacity', s.capacity + ' Ah'],
		['Charge voltage limit', fix(s.chargeVoltage, 2, 'V')],
		['Charge current limit', s.chargeCurrent + ' A']
	]);
	table(cards, 'Power flow', [
		['Grid', val(inv.src, (v) => v.grid ? 'on' : 'off')],
		['Grid voltage', val(inv.gridVoltage, (v) => fix(v, 1, 'V'))],
		['Grid frequency', val(inv.day, (v) => fix(v.gridFrequency, 2, 'Hz'))],
		['Grid power', val(inv.power, (v) => v.grid + ' W')],
		['Inverter power', val(inv.power, (v) => v.inverter + ' W')],
		['Load power', val(inv.power, (v) => v.load + ' W')],
		['Battery power', val(inv.src, (v) => v.battery + ' W')],
		['PV1 power', val(inv.src, (v) => v.pv1 + ' W')],
		['PV2 power', val(inv.src, (v) => v.pv2 + ' W')],
		['SOC', val(inv.src, (v) => v.soc + ' %')]
	]);
	table(cards, 'BMS link', [
		['Voltage', val(inv.bms, (v) => fix(v.voltage, 2, 'V'))],
		['Current', val(inv.bms, (v) => v.current + ' A')],
		['SOC', val(inv.bms, (v) => v.soc + ' %')],
		['Discharge voltage limit', val(inv.bms, (v) => fix(v.dischargeVoltage, 2, 'V'))],
		['Charge current limit', val(inv.bms, (v) => v.chargeCurrent + ' A')],
		['Discharge current limit', val(inv.bms, (v) => v.dischargeCurrent + ' A')],
		['Max charge current', val(inv.bms, (v) => v.maxCharge + ' A')],
		['Max discharge current', val(inv.bms, (v) => v.maxDischarge + ' A')],
		['Alarm', val(inv.bms, (v) => hex(v.alarm, 4)), inv.bms && inv.bms.alarm],
		['Fault', val(inv.bms, (v) => hex(v.fault, 4)), inv.bms && inv.bms.fault],
		['Protocol', val(inv.bms, (v) => v.protocol)]
	]);
	const faults = inv.faults ? invBits(inv.faults.faults, 'F', INV_FAULTS) : [];
	const warnings = inv.faults ? invBits(inv.faults.warnings, 'W', INV_WARNINGS) : [];
	table(cards, 'Faults', [
		['Faults', val(inv.faults, () => faults.join(', ') || 'none'), faults.length],
		['Warnings', val(inv.faults, () => warnings.join(', ') || 'none'), warnings.length]
	]);
	table(cards, 'Energy today', [
		['PV', val(inv.pvDay, (v) => fix(v, 1, 'kWh'))],
		['Load', val(inv.day, (v) => fix(v.load, 1, 'kWh'))],
		['Grid import', val(inv.day, (v) => fix(v.gridImport, 1, 'kWh'))],
		['Grid export', val(inv.day, (v) => fix(v.gridExport, 1, 'kWh'))],
		['Battery charge', val(inv.day, (v) => fix(v.charge, 1, 'kWh'))],
		['Battery discharge', val(inv.day, (v) => fix(v.discharge, 1, 'kWh'))]
	]);
	table(cards, 'Inverter identifiers', [
		['Type', val(inv.id, (v) => INV_TYPES[v.type] || hex(v.type, 4))],
		['Serial number', val(inv.id, (v) => v.sn)],
		['Main firmware', val(inv.id, (v) => [v.main[2], v.main[1], v.main[0]].map(word).join('-'))],
		['HMI firmware', val(inv.id, (v) => word(v.commHi) + '-' + word(v.commLo))],
		['Protocol', val(inv.id, (v) => (v.protocol >> 8) + '.' + (v.protocol & 0xFF))],
		['Modbus address', val(inv.id, (v) => v.address)],
		['Phases', val(inv.id, (v) => v.mpptPhases & 0x0F)],
		['MPPT', val(inv.id, (v) => v.mpptPhases >> 8 & 0x0F)]
	]);
}

/******************************************************************************
 * Requests go one after another, the server handles one connection at a time
 */
async function get(url){
	const abort = new AbortController();
	const timer = setTimeout(() => abort.abort(), 5000);
	try{
		const response = await fetch(url, {cache: 'no-store', signal: abort.signal});
		if(!response.ok) throw new Error('HTTP ' + response.status);
		return await response.arrayBuffer();
	}finally{
		clearTimeout(timer);
	}
}

async function update(cycle){
	const statusbox = document.querySelector('.statusbox');
	try{
		showBatteries(readBatteries(await get('battery.bin')));
		if(cycle % 10 == 0) showInfo(readInfo(await get('batinfo.bin')));
		if(currentTab() == 'inverter') showInverter(readInverter(await get('inverter.bin')));
		statusbox.classList.add('hide');
	}catch(error){
		setText(statusbox, error.name == 'AbortError' ? 'Connection timeout' : 'No data: ' + error.message);
		statusbox.classList.remove('hide');
	}
	setTimeout(update, 1000, cycle + 1);
}

addEventListener('hashchange', showTab);
showTab();
update(0);
