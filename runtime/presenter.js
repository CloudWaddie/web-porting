const shader = `
struct Vertex { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@vertex fn vertex(@builtin(vertex_index) i: u32) -> Vertex {
  let p = array(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3))[i];
  return Vertex(vec4f(p,0,1), p * vec2f(0.5,-0.5) + vec2f(0.5));
}
@group(0) @binding(0) var image: texture_2d<f32>;
@fragment fn fragment(in: Vertex) -> @location(0) vec4f {
  let size = vec2i(textureDimensions(image));
  let pixel = clamp(vec2i(in.uv * vec2f(size)), vec2i(0), size - vec2i(1));
  return textureLoad(image, pixel, 0);
}`;

export async function createPresenter(canvas, fallback) {
  const adapter = await navigator.gpu?.requestAdapter();
  if (!adapter) throw new Error('WebGPU adapter unavailable');
  const device = await adapter.requestDevice();
  const context = canvas.getContext('webgpu');
  const format = navigator.gpu.getPreferredCanvasFormat();
  context.configure({ device, format, alphaMode: 'opaque' });
  const module = device.createShaderModule({ code: shader });
  const pipeline = device.createRenderPipeline({
    layout: 'auto', vertex: { module }, fragment: { module, targets: [{ format }] }
  });
  let texture, binding, width, height, pending, scheduled;
  let lost = false;
  device.lost.then(info => {
    lost = true;
    console.info('WebGPU device lost:', info.message);
    fallback();
  });

  function render() {
    scheduled = false;
    if (lost) return;
    const frame = pending;
    if (frame.width !== width || frame.height !== height) {
      width = canvas.width = frame.width;
      height = canvas.height = frame.height;
      texture?.destroy();
      texture = device.createTexture({
        size: [width, height], format: 'rgba8unorm',
        usage: GPUTextureUsage.COPY_DST | GPUTextureUsage.TEXTURE_BINDING
      });
      binding = device.createBindGroup({
        layout: pipeline.getBindGroupLayout(0), entries: [{ binding: 0, resource: texture.createView() }]
      });
    }
    device.queue.writeTexture({ texture }, frame.data, { bytesPerRow: width * 4 }, [width, height]);
    const encoder = device.createCommandEncoder();
    const pass = encoder.beginRenderPass({ colorAttachments: [{
      view: context.getCurrentTexture().createView(), loadOp: 'clear', storeOp: 'store',
      clearValue: { r: 0, g: 0, b: 0, a: 1 }
    }] });
    pass.setPipeline(pipeline);
    pass.setBindGroup(0, binding);
    pass.draw(3);
    pass.end();
    device.queue.submit([encoder.finish()]);
  }

  return frame => {
    pending = frame;
    if (!scheduled) {
      scheduled = true;
      requestAnimationFrame(render);
    }
  };
}
