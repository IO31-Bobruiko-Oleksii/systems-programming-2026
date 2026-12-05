import sigrokdecode as srd

# priority code -> active object of the LR5 firmware (same table as tools/lr5_timeline.py)
AO = ('Idle', 'Capture', 'Logger', 'Console', 'Uart', 'Bus', 'Control', 'Sensor')


class Decoder(srd.Decoder):
    api_version = 3
    id = 'ao_trace'
    name = 'AO trace'
    longname = 'QP/C active object on trace pins'
    desc = 'Priority of the running FreeRTOS task on 3 pins, shown as the active object name.'
    license = 'gplv2+'
    inputs = ['logic']
    outputs = []
    tags = ['Embedded/industrial']
    channels = (
        {'id': 'p0', 'name': 'P0', 'desc': 'Priority bit 0 (D0)'},
        {'id': 'p1', 'name': 'P1', 'desc': 'Priority bit 1 (D1)'},
        {'id': 'p2', 'name': 'P2', 'desc': 'Priority bit 2 (D7)'},
    )
    annotations = tuple(('ao%d' % i, AO[i]) for i in range(8))
    annotation_rows = (('ao', 'Active object', tuple(range(8))),)

    def reset(self):
        pass

    def start(self):
        self.out_ann = self.register(srd.OUTPUT_ANN)

    def put_ao(self, ss, es, code):
        self.put(ss, es, self.out_ann, [code, ['%s (%d)' % (AO[code], code), AO[code], AO[code][0]]])

    @staticmethod
    def code(pins):
        return (pins[0] & 1) | ((pins[1] & 1) << 1) | ((pins[2] & 1) << 2)

    def decode(self):
        pins = self.wait()
        code = self.code(pins)
        ss = self.samplenum
        while True:
            pins = self.wait([{0: 'e'}, {1: 'e'}, {2: 'e'}])
            new = self.code(pins)
            if new != code:
                self.put_ao(ss, self.samplenum, code)
                ss, code = self.samplenum, new
