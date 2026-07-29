#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include <opencv2/opencv.hpp>

class ZedFeedViewer : public rclcpp::Node
{
public:
    ZedFeedViewer() : Node("zed_feed_viewer")
    {
        subscription_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
            "/zed0/zed_node/rgb/color/rect/image/compressed",
            rclcpp::SensorDataQoS(),
            std::bind(&ZedFeedViewer::image_callback, this, std::placeholders::_1)
        );

        RCLCPP_INFO(this->get_logger(), "Subscribed to ZED compressed RGB feed, waiting for frames...");
    }

private:
    rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr subscription_;

    void image_callback(const sensor_msgs::msg::CompressedImage::SharedPtr msg)
    {
        cv::Mat frame = cv::imdecode(cv::Mat(msg->data), cv::IMREAD_COLOR);
        if (frame.empty())
        {
            RCLCPP_WARN(this->get_logger(), "Failed to decode image");
            return;
        }

        cv::imshow("ZED2i Feed", frame);

        if (cv::waitKey(1) == 'q')
        {
            RCLCPP_INFO(this->get_logger(), "Quitting...");
            rclcpp::shutdown();
        }
    }
};

int main(int argc, char* argv[])
{
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<ZedFeedViewer>());
    cv::destroyAllWindows();
    rclcpp::shutdown();
    return 0;
}