/* Noyes: neural forward pass only. No game rules or search.

   Build eval.wasm in the c-wasm image (adjust the Eigen include path if needed):
   sudo docker run --rm -v $(pwd):/src -u $(id -u):$(id -g) --mount type=bind,source=$(pwd),target=/home/src c-wasm em++ -I ./ -I /usr/include/eigen3 -std=c++11 -O3 -DNDEBUG -s STANDALONE_WASM -s INITIAL_MEMORY=4194304 -s STACK_SIZE=1048576 -s ALLOW_MEMORY_GROWTH=0 -s EXPORTED_FUNCTIONS="['_getInputFeaturesBuffer','_getFeatureCount','_getWeightsBuffer','_getWeightsByteSize','_loadWeights','_weightsReady','_evaluate_eval']" -Wl,--no-entry noyes.cpp -o eval.wasm

   Weight order: export_noyes.py, noyes-fp32-v1 (little-endian float32).
   Architecture: 8 input planes, 32 channels, 4 residual blocks, 64 hidden units.
*/

#define EIGEN_DONT_PARALLELIZE
#define EIGEN_NO_MALLOC
#include <Eigen/Core>
#include <cmath>
#include <limits>

#define _BOARD_WIDTH       8
#define _BOARD_SIZE       64
#define _INPUT_PLANES      8
#define _FEATURE_COUNT   512
#define _CHANNELS         32
#define _RESIDUAL_BLOCKS   4
#define _HIDDEN_UNITS     64

static constexpr unsigned int stemCount = _CHANNELS * (_INPUT_PLANES + 1);
static constexpr unsigned int depthwiseCount = _CHANNELS * (9 + 1);
static constexpr unsigned int pointwiseCount = _CHANNELS * (_CHANNELS + 1);
static constexpr unsigned int blockCount = 2 * (depthwiseCount + pointwiseCount);
static constexpr unsigned int hiddenCount = _HIDDEN_UNITS * (_CHANNELS * _BOARD_SIZE + 1);
static constexpr unsigned int headCount = _HIDDEN_UNITS + 1;
static constexpr unsigned int weightCount = stemCount + _RESIDUAL_BLOCKS * blockCount + hiddenCount + headCount;

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "Noyes requires IEEE binary32.");
static_assert(weightCount == 142497, "Noyes weight layout mismatch.");

/**************************************************************************************************
 Globals */

/* All tensors are channel-first, with contiguous rows of 64 spatial values.
   Static scratch storage: one evaluation at a time per module instance. */
alignas(16) static float inputFeaturesBuffer[_FEATURE_COUNT];
alignas(16) static float weightsBuffer[weightCount];
alignas(16) static float reflectedFeatures[_FEATURE_COUNT];
alignas(16) static float activation[_CHANNELS * _BOARD_SIZE];
alignas(16) static float scratch1[_CHANNELS * _BOARD_SIZE];
alignas(16) static float scratch2[_CHANNELS * _BOARD_SIZE];
alignas(16) static float hiddenBuffer[_HIDDEN_UNITS];
static bool ready = false;
static bool mirrorAverage = true;

/**************************************************************************************************
 Public interface */

extern "C"
  {
    float* getInputFeaturesBuffer(void);
    unsigned int getFeatureCount(void);
    float* getWeightsBuffer(void);
    unsigned int getWeightsByteSize(void);
    int loadWeights(unsigned int, unsigned int);
    int weightsReady(void);
    float evaluate_eval(void);
  }

float* getInputFeaturesBuffer(void)
  {
    return inputFeaturesBuffer;
  }

unsigned int getFeatureCount(void)
  {
    return _FEATURE_COUNT;
  }

float* getWeightsBuffer(void)
  {
    return weightsBuffer;
  }

unsigned int getWeightsByteSize(void)
  {
    return sizeof(weightsBuffer);
  }

/* Call after copying the complete weight file into weightsBuffer.
   mirror: 1 = reflection average, 0 = single orientation (from the manifest).
   Return 1 for success, 0 for rejection. A failed load disables evaluation.
   Do not modify weightsBuffer between successful loadWeights() and evaluation. */
int loadWeights(unsigned int byteCount, unsigned int mirror)
  {
    ready = false;

    if(byteCount != sizeof(weightsBuffer) || mirror > 1)
      return 0;

    for(unsigned int i = 0; i < weightCount; i++)
      if(!std::isfinite(weightsBuffer[i]))
        return 0;

    mirrorAverage = (mirror == 1);
    ready = true;
    return 1;
  }

int weightsReady(void)
  {
    return ready ? 1 : 0;
  }

/**************************************************************************************************
 Neural operations */

/* PyTorch Conv2d is cross-correlation, not kernel-flipped convolution.
   Each channel has its own 3 x 3 kernel, with zero padding and a learned bias. */
static void depthwise(const float* input, float* output, const float*& cursor)
  {
    const float* weights = cursor;
    const float* biases = weights + _CHANNELS * 9;
    cursor = biases + _CHANNELS;

    for(int c = 0; c < _CHANNELS; c++)
      {
        const float* kernel = weights + c * 9;
        const float* plane = input + c * _BOARD_SIZE;
        float* result = output + c * _BOARD_SIZE;

        for(int y = 0; y < _BOARD_WIDTH; y++)
          for(int x = 0; x < _BOARD_WIDTH; x++)
            {
              float v = biases[c];
              for(int ky = 0; ky < 3; ky++)
                {
                  int yy = y + ky - 1;
                  if(yy < 0 || yy >= _BOARD_WIDTH)
                    continue;

                  for(int kx = 0; kx < 3; kx++)
                    {
                      int xx = x + kx - 1;
                      if(xx >= 0 && xx < _BOARD_WIDTH)
                        v += kernel[ky * 3 + kx] * plane[yy * _BOARD_WIDTH + xx];
                    }
                }
              result[y * _BOARD_WIDTH + x] = (v < 0.0f) ? 0.0f : v;
            }
      }
    return;
  }

/* A 1x1 convolution mixes channels independently at each spatial location.
   PyTorch C-order [out, in, 1, 1] maps directly onto a row-major Eigen matrix. */
template<int InChannels>
static void pointwise(const float* input, float* output, const float*& cursor, bool relu)
  {
    typedef Eigen::Matrix<float, InChannels, _BOARD_SIZE, Eigen::RowMajor> Input;
    typedef Eigen::Matrix<float, _CHANNELS, InChannels, Eigen::RowMajor> Weights;
    typedef Eigen::Matrix<float, _CHANNELS, _BOARD_SIZE, Eigen::RowMajor> Output;

    Eigen::Map<const Input> x(input);
    Eigen::Map<const Weights> w(cursor);
    cursor += _CHANNELS * InChannels;
    Eigen::Map<const Eigen::Matrix<float, _CHANNELS, 1> > b(cursor);
    cursor += _CHANNELS;
    Eigen::Map<Output> y(output);

    y.noalias() = w * x;
    y.colwise() += b;
    if(relu)
      y = y.cwiseMax(0.0f);

    return;
  }

static float singleOrientation(const float* features)
  {
    typedef Eigen::Matrix<float, _CHANNELS, _BOARD_SIZE, Eigen::RowMajor> Activation;
    typedef Eigen::Matrix<float, _HIDDEN_UNITS, _CHANNELS * _BOARD_SIZE, Eigen::RowMajor> HiddenWeights;
    typedef Eigen::Matrix<float, _CHANNELS * _BOARD_SIZE, 1> Flat;
    typedef Eigen::Matrix<float, _HIDDEN_UNITS, 1> Hidden;

    const float* cursor = weightsBuffer;

    pointwise<_INPUT_PLANES>(features, activation, cursor, true);

    Eigen::Map<Activation> x(activation);
    Eigen::Map<const Activation> residualOutput(scratch2);

    for(int i = 0; i < _RESIDUAL_BLOCKS; i++)
      {
        depthwise(activation, scratch1, cursor);
        pointwise<_CHANNELS>(scratch1, scratch2, cursor, true);
        depthwise(scratch2, scratch1, cursor);
        pointwise<_CHANNELS>(scratch1, scratch2, cursor, false);
        x = (x + residualOutput).cwiseMax(0.0f);
      }

    Eigen::Map<const Flat> flat(activation);                        //  Flattening a row-major [channel, square] matrix preserves PyTorch order.
    Eigen::Map<const HiddenWeights> w(cursor);
    cursor += _HIDDEN_UNITS * _CHANNELS * _BOARD_SIZE;
    Eigen::Map<const Hidden> b(cursor);
    cursor += _HIDDEN_UNITS;
    Eigen::Map<Hidden> hidden(hiddenBuffer);
    hidden.noalias() = w * flat;
    hidden += b;
    hidden = hidden.cwiseMax(0.0f);

    Eigen::Map<const Hidden> head(cursor);
    cursor += _HIDDEN_UNITS;
    float v = std::tanh(head.dot(hidden) + *cursor++);

    if(cursor != weightsBuffer + weightCount || !std::isfinite(v))
      return std::numeric_limits<float>::quiet_NaN();

    if(v > 0.999999f)                                               //  Clamp EACH orientation before averaging, exactly as in PyTorch.
      v = 0.999999f;
    else if(v < -0.999999f)
      v = -0.999999f;

    return v;
  }

float evaluate_eval(void)
  {
    if(!ready)
      return std::numeric_limits<float>::quiet_NaN();

    for(unsigned int i = 0; i < _FEATURE_COUNT; i++)
      if(!std::isfinite(inputFeaturesBuffer[i]))
        return std::numeric_limits<float>::quiet_NaN();

    float a = singleOrientation(inputFeaturesBuffer);
    if(!mirrorAverage)
      return a;
                                                                    //  Reverse columns within every row of every plane.
                                                                    //  Never reverse rows, swap sides or change plane order:
                                                                    //  Lisp already normalized perspective.
    for(unsigned int i = 0; i < _FEATURE_COUNT; i++)
      reflectedFeatures[i] = inputFeaturesBuffer[i ^ 7];

    float b = singleOrientation(reflectedFeatures);
    return (a + b) * 0.5f;
  }
