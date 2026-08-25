#include "OcrEngine.h"

#if !defined(OCR_BACKEND_LOCAL) && !defined(OCR_BACKEND_REMOTE)
#error "Configure the target with OCR_BACKEND_LOCAL or OCR_BACKEND_REMOTE"
#endif

#if defined(OCR_BACKEND_REMOTE)
#include "RemoteOcrProvider.h"
#endif

#if defined(OCR_BACKEND_LOCAL)
#include "include/postprocess_op.h"
#include "include/preprocess_op.h"
#include "include/utility.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QStringList>

#include <paddle_inference_api.h>
#include <opencv2/imgproc.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(OCR_BACKEND_LOCAL)
class LocalPaddleOcrProvider final : public IOcrProvider
{
    using TextBox = std::vector<std::vector<int>>;
    using TextBoxes = std::vector<TextBox>;

public:
    QString name() const override
    {
        return QStringLiteral("local");
    }

    OcrResponse recognize(const QImage &sourceImage) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        QElapsedTimer timer;
        timer.start();

        OcrResponse response;
        response.provider = name();
        try {
            if (!initialize(response.error)) {
                response.elapsedMs = timer.elapsed();
                return response;
            }

            QImage rgbImage = sourceImage.convertToFormat(QImage::Format_RGB888);
            cv::Mat rgbMat(
                rgbImage.height(),
                rgbImage.width(),
                CV_8UC3,
                rgbImage.bits(),
                static_cast<size_t>(rgbImage.bytesPerLine()));
            cv::Mat image;
            cv::cvtColor(rgbMat, image, cv::COLOR_RGB2BGR);

            auto boxes = detectText(image);
            sortBoxes(boxes);

            QStringList lines;
            for (const auto &box : boxes) {
                const cv::Mat crop = PaddleOCR::Utility::GetRotateCropImage(image, box);
                const auto [text, confidence] = recognizeText(crop);
                if (!text.empty()) {
                    lines.append(
                        QStringLiteral("%1  [%2%]")
                            .arg(QString::fromStdString(text))
                            .arg(confidence * 100.0F, 0, 'f', 1));
                }
            }

            response.text = lines.isEmpty()
                ? QStringLiteral("未识别到文字")
                : lines.join(QLatin1Char('\n'));
        } catch (const std::exception &exception) {
            response.error =
                QStringLiteral("Paddle Inference 推理失败：%1")
                    .arg(QString::fromUtf8(exception.what()));
        } catch (...) {
            response.error = QStringLiteral("Paddle Inference 推理失败：未知错误");
        }

        response.elapsedMs = timer.elapsed();
        return response;
    }

private:
    static std::shared_ptr<paddle_infer::Predictor>
    createPredictor(const QString &modelDirectory)
    {
        paddle_infer::Config config;
        const QDir directory(modelDirectory);
        config.SetModel(
            directory.filePath(QStringLiteral("inference.json")).toStdString(),
            directory.filePath(QStringLiteral("inference.pdiparams")).toStdString());
        config.DisableGpu();
        const unsigned int hardwareThreads = std::thread::hardware_concurrency();
        config.SetCpuMathLibraryNumThreads(
            std::max(1, static_cast<int>(hardwareThreads == 0 ? 2 : hardwareThreads / 2)));
        config.SwitchUseFeedFetchOps(false);
        config.SwitchSpecifyInputNames(true);
        config.SwitchIrOptim(true);
        config.DisableGlogInfo();
        return paddle_infer::CreatePredictor(config);
    }

    bool initialize(QString &error)
    {
        if (detectionPredictor_ && recognitionPredictor_) {
            return true;
        }

        const QDir resourcesDirectory(
            QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources"));
        const QDir modelDirectory(resourcesDirectory.filePath(QStringLiteral("models")));
        const QString detectionModel =
            modelDirectory.filePath(QStringLiteral("PP-OCRv4_mobile_det_infer"));
        const QString recognitionModel =
            modelDirectory.filePath(QStringLiteral("PP-OCRv4_mobile_rec_infer"));
        const QString dictionary =
            modelDirectory.filePath(QStringLiteral("ppocr_keys_v1.txt"));

        const QStringList requiredFiles{
            QDir(detectionModel).filePath(QStringLiteral("inference.json")),
            QDir(detectionModel).filePath(QStringLiteral("inference.pdiparams")),
            QDir(recognitionModel).filePath(QStringLiteral("inference.json")),
            QDir(recognitionModel).filePath(QStringLiteral("inference.pdiparams")),
            dictionary,
        };
        for (const QString &file : requiredFiles) {
            if (!QFileInfo::exists(file)) {
                error = QStringLiteral("缺少 PaddleOCR 模型文件：%1").arg(file);
                return false;
            }
        }

        detectionPredictor_ = createPredictor(detectionModel);
        recognitionPredictor_ = createPredictor(recognitionModel);
        if (!detectionPredictor_ || !recognitionPredictor_) {
            error = QStringLiteral("Paddle Inference Predictor 创建失败。");
            return false;
        }

        labels_ = PaddleOCR::Utility::ReadDict(dictionary.toStdString());
        labels_.insert(labels_.begin(), "#");
        labels_.push_back(" ");

        const auto detectionInputs = detectionPredictor_->GetInputNames();
        const auto detectionOutputs = detectionPredictor_->GetOutputNames();
        const auto recognitionInputs = recognitionPredictor_->GetInputNames();
        const auto recognitionOutputs = recognitionPredictor_->GetOutputNames();
        if (detectionInputs.empty() || detectionOutputs.empty()
            || recognitionInputs.empty() || recognitionOutputs.empty()) {
            error = QStringLiteral("PaddleOCR 模型缺少输入或输出张量。");
            detectionPredictor_.reset();
            recognitionPredictor_.reset();
            return false;
        }
        detectionInputName_ = detectionInputs.front();
        detectionOutputName_ = detectionOutputs.front();
        recognitionInputName_ = recognitionInputs.front();
        recognitionOutputName_ = recognitionOutputs.front();
        return true;
    }

    TextBoxes detectText(const cv::Mat &source)
    {
        cv::Mat resized;
        float ratioHeight = 1.0F;
        float ratioWidth = 1.0F;
        resizeDetector_.Run(
            source, resized, "max", 1280, ratioHeight, ratioWidth, false);
        normalizeDetector_.Run(
            &resized,
            {0.485F, 0.456F, 0.406F},
            {1.0F / 0.229F, 1.0F / 0.224F, 1.0F / 0.225F},
            true);

        std::vector<float> input(
            static_cast<size_t>(3 * resized.rows * resized.cols), 0.0F);
        permuteDetector_.Run(&resized, input.data());

        auto inputTensor = detectionPredictor_->GetInputHandle(detectionInputName_);
        inputTensor->Reshape({1, 3, resized.rows, resized.cols});
        inputTensor->CopyFromCpu(input.data());
        if (!detectionPredictor_->Run()) {
            throw std::runtime_error("detection predictor execution failed");
        }

        auto outputTensor = detectionPredictor_->GetOutputHandle(detectionOutputName_);
        const std::vector<int> outputShape = outputTensor->shape();
        if (outputShape.size() != 4) {
            throw std::runtime_error("unexpected detection output shape");
        }

        const int height = outputShape[2];
        const int width = outputShape[3];
        std::vector<float> output(tensorElementCount(outputShape));
        outputTensor->CopyToCpu(output.data());

        cv::Mat probability(height, width, CV_32F, output.data());
        cv::Mat bitmap;
        cv::threshold(probability, bitmap, 0.3, 255, cv::THRESH_BINARY);
        bitmap.convertTo(bitmap, CV_8UC1);

        auto boxes = dbPostProcessor_.BoxesFromBitmap(
            probability, bitmap, 0.5F, 1.6F, "fast");
        return dbPostProcessor_.FilterTagDetRes(
            boxes, ratioHeight, ratioWidth, source);
    }

    std::pair<std::string, float> recognizeText(const cv::Mat &source)
    {
        if (source.empty()) {
            return {};
        }

        cv::Mat resized;
        const float ratio = static_cast<float>(source.cols) / source.rows;
        const float maxRatio = std::max(320.0F / 48.0F, ratio);
        resizeRecognizer_.Run(source, resized, maxRatio, false, {3, 48, 320});
        normalizeRecognizer_.Run(
            &resized, {0.5F, 0.5F, 0.5F}, {2.0F, 2.0F, 2.0F}, true);

        std::vector<cv::Mat> batch{resized};
        std::vector<float> input(
            static_cast<size_t>(3 * resized.rows * resized.cols), 0.0F);
        permuteRecognizer_.Run(batch, input.data());

        auto inputTensor = recognitionPredictor_->GetInputHandle(recognitionInputName_);
        inputTensor->Reshape({1, 3, resized.rows, resized.cols});
        inputTensor->CopyFromCpu(input.data());
        if (!recognitionPredictor_->Run()) {
            throw std::runtime_error("recognition predictor execution failed");
        }

        auto outputTensor = recognitionPredictor_->GetOutputHandle(recognitionOutputName_);
        const std::vector<int> outputShape = outputTensor->shape();
        if (outputShape.size() != 3) {
            throw std::runtime_error("unexpected recognition output shape");
        }

        std::vector<float> output(tensorElementCount(outputShape));
        outputTensor->CopyToCpu(output.data());

        const int timeSteps = outputShape[1];
        const int classes = outputShape[2];
        std::string text;
        float totalScore = 0.0F;
        int characterCount = 0;
        int lastIndex = 0;
        for (int step = 0; step < timeSteps; ++step) {
            const float *begin = output.data() + static_cast<size_t>(step * classes);
            const float *end = begin + classes;
            const int index = static_cast<int>(
                std::distance(begin, std::max_element(begin, end)));
            if (index > 0 && index != lastIndex
                && index < static_cast<int>(labels_.size())) {
                text += labels_[index];
                totalScore += begin[index];
                ++characterCount;
            }
            lastIndex = index;
        }

        const float confidence =
            characterCount == 0 ? 0.0F : totalScore / characterCount;
        return {text, confidence};
    }

    static size_t tensorElementCount(const std::vector<int> &shape)
    {
        size_t count = 1;
        for (const int dimension : shape) {
            if (dimension <= 0) {
                throw std::runtime_error("invalid output tensor shape");
            }
            count *= static_cast<size_t>(dimension);
        }
        return count;
    }

    static int minimumCoordinate(const TextBox &box, size_t coordinate)
    {
        if (box.empty()
            || std::any_of(
                box.begin(),
                box.end(),
                [coordinate](const auto &point) {
                    return point.size() <= coordinate;
                })) {
            throw std::runtime_error("invalid text box coordinates");
        }
        return (*std::min_element(
            box.begin(),
            box.end(),
            [coordinate](const auto &left, const auto &right) {
                return left[coordinate] < right[coordinate];
            }))[coordinate];
    }

    static void sortBoxes(TextBoxes &boxes)
    {
        std::stable_sort(
            boxes.begin(),
            boxes.end(),
            [](const TextBox &left, const TextBox &right) {
                return minimumCoordinate(left, 1) < minimumCoordinate(right, 1);
            });

        constexpr int sameLineTolerance = 12;
        auto lineBegin = boxes.begin();
        while (lineBegin != boxes.end()) {
            const int lineY = minimumCoordinate(*lineBegin, 1);
            auto lineEnd = std::next(lineBegin);
            while (lineEnd != boxes.end()
                   && std::abs(minimumCoordinate(*lineEnd, 1) - lineY)
                       <= sameLineTolerance) {
                ++lineEnd;
            }
            std::stable_sort(
                lineBegin,
                lineEnd,
                [](const TextBox &left, const TextBox &right) {
                    return minimumCoordinate(left, 0) < minimumCoordinate(right, 0);
                });
            lineBegin = lineEnd;
        }
    }

    std::shared_ptr<paddle_infer::Predictor> detectionPredictor_;
    std::shared_ptr<paddle_infer::Predictor> recognitionPredictor_;
    std::string detectionInputName_;
    std::string detectionOutputName_;
    std::string recognitionInputName_;
    std::string recognitionOutputName_;
    std::vector<std::string> labels_;
    PaddleOCR::ResizeImgType0 resizeDetector_;
    PaddleOCR::Normalize normalizeDetector_;
    PaddleOCR::Permute permuteDetector_;
    PaddleOCR::DBPostProcessor dbPostProcessor_;
    PaddleOCR::CrnnResizeImg resizeRecognizer_;
    PaddleOCR::Normalize normalizeRecognizer_;
    PaddleOCR::PermuteBatch permuteRecognizer_;
    std::mutex mutex_;
};
#endif

class OcrEngine::Impl
{
public:
    explicit Impl(OcrConfiguration configuration)
        : configuration_(std::move(configuration))
    {
#if defined(OCR_BACKEND_REMOTE)
        provider_ = std::make_unique<RemoteOcrProvider>(configuration_);
#else
        provider_ = std::make_unique<LocalPaddleOcrProvider>();
#endif
    }

    OcrResponse recognize(const QImage &image)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return provider_->recognize(image);
    }

    void setConfiguration(const OcrConfiguration &configuration)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configuration_ = configuration;
#if defined(OCR_BACKEND_REMOTE)
        provider_ = std::make_unique<RemoteOcrProvider>(configuration_);
#endif
    }

    OcrConfiguration configuration() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return configuration_;
    }

    QString checkRemoteReady()
    {
        std::lock_guard<std::mutex> lock(mutex_);
#if defined(OCR_BACKEND_REMOTE)
        return static_cast<RemoteOcrProvider *>(provider_.get())->checkReady();
#else
        return QStringLiteral("当前应用编译为本地动态库 OCR。");
#endif
    }

private:
    OcrConfiguration configuration_;
    std::unique_ptr<IOcrProvider> provider_;
    mutable std::mutex mutex_;
};

OcrEngine::OcrEngine(OcrConfiguration configuration)
    : impl_(std::make_unique<Impl>(std::move(configuration)))
{
}

OcrEngine::~OcrEngine() = default;

OcrResponse OcrEngine::recognize(const QImage &image)
{
    if (image.isNull()) {
        OcrResponse response;
        response.error = QStringLiteral("拍摄图片为空，无法进行 OCR。");
        return response;
    }
    return impl_->recognize(image);
}

void OcrEngine::setConfiguration(const OcrConfiguration &configuration)
{
    impl_->setConfiguration(configuration);
}

OcrConfiguration OcrEngine::configuration() const
{
    return impl_->configuration();
}

QString OcrEngine::checkRemoteReady()
{
    return impl_->checkRemoteReady();
}
