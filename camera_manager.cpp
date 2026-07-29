#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include "rover_interface/srv/switch_camera.hpp"

class CameraManager : public rclcpp::Node
{
public:
    CameraManager() : Node("camera_manager"), active_camera_("zed")
    {
        // Subscribe to both cameras (always active, local traffic only)
        sub_zed_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
            "/zed0/zed_node/rgb/color/rect/image/compressed",
            rclcpp::SensorDataQoS(),
            std::bind(&CameraManager::zed_callback, this, std::placeholders::_1)
        );

        sub_realsense_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
            "/camera/camera/color/image_raw/compressed",
            rclcpp::SensorDataQoS(),
            std::bind(&CameraManager::realsense_callback, this, std::placeholders::_1)
        );

        // Single republished topic — this is the ONLY one that should
        // cross the radio link to the laptop.
        pub_shared_ = this->create_publisher<sensor_msgs::msg::CompressedImage>(
            "/shared_camera_topic",
            rclcpp::SensorDataQoS()
        );

        service_ = this->create_service<rover_interface::srv::SwitchCamera>(
            "switch_camera",
            std::bind(&CameraManager::switch_camera_callback, this,
                      std::placeholders::_1, std::placeholders::_2)
        );

        RCLCPP_INFO(this->get_logger(), "Camera Manager ready. Active camera: zed");
    }

private:
    rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr sub_zed_;
    rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr sub_realsense_;
    rclcpp::Publisher<sensor_msgs::msg::CompressedImage>::SharedPtr pub_shared_;
    rclcpp::Service<rover_interface::srv::SwitchCamera>::SharedPtr service_;
    std::string active_camera_;

    void zed_callback(const sensor_msgs::msg::CompressedImage::SharedPtr msg)
    {
        if (active_camera_ == "zed")
        {
            pub_shared_->publish(*msg);
        }
        // else: silently drop — no republish, no radio traffic
    }

    void realsense_callback(const sensor_msgs::msg::CompressedImage::SharedPtr msg)
    {
        if (active_camera_ == "realsense")
        {
            pub_shared_->publish(*msg);
        }
    }

    void switch_camera_callback(
        const std::shared_ptr<rover_interface::srv::SwitchCamera::Request> request,
        std::shared_ptr<rover_interface::srv::SwitchCamera::Response> response)
    {
        std::string camera_name = request->camera_name;
        for (auto& c : camera_name) c = tolower(c);

        if (camera_name != "zed" && camera_name != "realsense")
        {
            response->success = false;
            response->message = "Unknown camera: " + camera_name + ". Use 'zed' or 'realsense'.";
            return;
        }

        if (camera_name == active_camera_)
        {
            response->success = true;
            response->message = camera_name + " is already active.";
            return;
        }

        active_camera_ = camera_name;
        RCLCPP_INFO(this->get_logger(), "Switched active camera to: %s", camera_name.c_str());
        response->success = true;
        response->message = "Switched to " + camera_name + ".";
    }
};

int main(int argc, char* argv[])
{
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<CameraManager>());
    rclcpp::shutdown();
    return 0;
}