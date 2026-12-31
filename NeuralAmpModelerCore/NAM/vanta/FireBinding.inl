// The FIRE bank owns its matrices and is attached once, before playback.
nam::vanta::FireWeights* _fireKnobs = nullptr;
bool movingFire() const noexcept
{
  return _fireKnobs && _fireKnobs->moving;
}

public:
void bindFire(nam::vanta::FireWeights& w, const A2FastModel& b, const A2FastModel& c, const A2FastModel& d)
{
  if (Channels != 8 || _global_condition_size != 5)
    throw std::runtime_error("FIRE shape");
  for (auto* q : {&b, &c, &d})
  {
    if (_global_condition_size != q->_global_condition_size || _head_scale != q->_head_scale || _head_b != q->_head_b
        || GetExpectedSampleRate() != q->GetExpectedSampleRate())
      throw std::runtime_error("FIRE configuration mismatch");
    for (int i = 0; i < kNumLayers; i++)
    {
      auto& a = _layers[i];
      auto& l = q->_layers[i];
      if (a.dilation != l.dilation || a.kernel_size != l.kernel_size || a.conv_w.size() != l.conv_w.size()
          || a.mixin_w.size() != l.mixin_w.size() || a.conv_b != l.conv_b || a.l1x1_b != l.l1x1_b
          || a.l1x1_w != l.l1x1_w
          || !std::equal(a.mixin_w.begin() + Channels, a.mixin_w.end(), l.mixin_w.begin() + Channels))
        throw std::runtime_error("FIRE locked parameters differ");
    }
  }
  w.append(Channels, _rechannel_w.data(), b._rechannel_w.data(), c._rechannel_w.data(), d._rechannel_w.data());
  for (int i = 0; i < kNumLayers; i++)
  {
    auto& a = _layers[i];
    auto& l = b._layers[i];
    auto& m = c._layers[i];
    auto& n = d._layers[i];
    w.append(int(a.conv_w.size()), a.conv_w.data(), l.conv_w.data(), m.conv_w.data(), n.conv_w.data());
    w.append(Channels, a.mixin_w.data(), l.mixin_w.data(), m.mixin_w.data(), n.mixin_w.data());
  }
  for (int i = 0; i < kHeadKernelSize; i++)
    w.append(Channels, _head_w[i].data(), b._head_w[i].data(), c._head_w[i].data(), d._head_w[i].data());
  w.seal(_has_cached_prewarm_state);
  _fireKnobs = &w;
}
// For a dormant head, the exact stationary input to every causal layer
// is the output of the preceding layer at DC. Fill its preallocated ring
// with that vector and evaluate one column, avoiding 6347 silent frames.
void primeFire(const double* params)
{
  _update_global_bias(params, 5);
  _cond[0] = 0.f;
  std::fill_n(_layer_in.data(), Channels, 0.f);
  std::fill_n(_head_sum.data(), Channels, 0.f);
  auto fill = [](auto& ring, const float* vector) {
    for (size_t j = 0; j < ring.size(); j += Channels)
      std::copy_n(vector, Channels, ring.data() + j);
  };
  for (int i = 0; i < kNumLayers; ++i)
  {
    auto& layer = _layers[i];
    fill(layer.history, _layer_in.data());
    layer.write_pos = layer.max_lookback;
    _layer_forward(i, _cond.data(), 1);
  }
  fill(_head_history, _head_sum.data());
  _head_write_pos = kHeadKernelSize - 1;
}

private:
