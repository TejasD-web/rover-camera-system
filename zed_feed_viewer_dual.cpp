#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include "rover_interface/srv/switch_camera.hpp"
#include <opencv2/opencv.hpp>

class ZedFeedViewer : public rclcpp::Node
{
public:
    ZedFeedViewer() : Node("zed_feed_viewer_dual")
    {
        subscription_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
            "/shared_camera_topic",
            rclcpp::SensorDataQoS(),
            std::bind(&ZedFeedViewer::image_callback, this, std::placeholders::_1)
        );

        switch_client_ = this->create_client<rover_interface::srv::SwitchCamera>("switch_camera");

        RCLCPP_INFO(this->get_logger(), "Viewing shared camera feed. Press '1' for ZED2i, '2' for RealSense D435, 'q' to quit.");

        cv::namedWindow("Rover Camera Feed", cv::WINDOW_NORMAL);
        cv::resizeWindow("Rover Camera Feed", 640, 480);
    }

private:
    rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr subscription_;
    rclcpp::Client<rover_interface::srv::SwitchCamera>::SharedPtr switch_client_;

    void call_switch_camera(const std::string& camera_name)
    {
        if (!switch_client_->wait_for_service(std::chrono::seconds(1)))
        {
            RCLCPP_WARN(this->get_logger(), "switch_camera service not available.");
            return;
        }

        auto request = std::make_shared<rover_interface::srv::SwitchCamera::Request>();
        request->camera_name = camera_name;

        switch_client_->async_send_request(request,
            [this](rclcpp::Client<rover_interface::srv::SwitchCamera>::SharedFuture future)
            {
                auto response = future.get();
                RCLCPP_INFO(this->get_logger(), "Switch response: %s", response->message.c_str());
            }
        );
    }

    void image_callback(const sensor_msgs::msg::CompressedImage::SharedPtr msg)
    {
        cv::Mat frame = cv::imdecode(cv::Mat(msg->data), cv::IMREAD_COLOR);
        if (frame.empty())
        {
            RCLCPP_WARN(this->get_logger(), "Failed to decode image");
            return;
        }

        cv::imshow("Rover Camera Feed", frame);

        int key = cv::waitKey(1);
        if (key == '1') {
            RCLCPP_INFO(this->get_logger(), "Requesting switch to ZED2i...");
            call_switch_camera("zed");
        } else if (key == '2') {
            RCLCPP_INFO(this->get_logger(), "Requesting switch to RealSense D435...");
            call_switch_camera("realsense");
        } else if (key == 'q') {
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