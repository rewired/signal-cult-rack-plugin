const fs=require('node:fs'),assert=require('node:assert')
const mod=new WebAssembly.Module(fs.readFileSync('build/lab.wasm'))
const {memory,check,render}=new WebAssembly.Instance(mod,{env:{sin:Math.sin,exp2:x=>2**x,tanh:Math.tanh}}).exports
const expected=new Float32Array(fs.readFileSync('build/expected.bin').buffer)
const actual=new Float32Array(memory.buffer,check(),48000*4)
let err=[0,0,0,0]
actual.forEach((v,n)=>err[n%4]=Math.max(err[n%4],Math.abs(v-expected[n])))
console.log('Native vs wasm max errors',err)
assert(err.every(e=>e<1e-5))
// Locking collapses the amplitude modulation between 220 and 221 Hz.
for(const pull of [0,1.4]){
    const ptr=render(0,5,220,0,1,.5,.12,0,pull)
    const y=new Float32Array(memory.buffer,ptr,480000)
    let rms=[]
    for(let n=360000;n<480000;n+=2400){
        const sum=y.subarray(n,n+2400).reduce((s,v)=>s+v*v,0)
        rms.push(Math.sqrt(sum/2400))
    }
    const variation=Math.max(...rms)-Math.min(...rms)
    console.log('Pull',pull,'RMS range',variation)
    assert(pull===0?variation>.4:variation<.01)
}
for(let mode=0;mode<7;mode++){
    const pair=new Float32Array(memory.buffer,render(mode%4,mode,220,110,[0,440,0,0,.4,1,0][mode],.5,.4,0,2),480000)
    assert(pair.every(Number.isFinite))
    for(const tone of [pair.subarray(0,240000),pair.subarray(240000)]){
        assert(tone.some(x=>x>.1)&&tone.some(x=>x<-.1))
        if(mode===0){
            let rises=0
            tone.forEach((x,j)=>{if(x>0&&tone[j-1]<=0)rises++})
            assert(Math.abs(rises-1100)<=1)
        }
    }
}
